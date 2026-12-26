#!/usr/bin/env python3
"""Audit real TS inputs and every literal UiLanguage::text call, without Qt.

Run with python3 -B tests/wave16-i18n.py. --catalogs-only skips build-wiring
checks. No files are generated. C++ comments, escapes, raw strings and adjacent literals are
handled; simple const-char forwarding helpers (Tailscale errors) are followed.
"""

import argparse
from collections import Counter, defaultdict
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
LOCALES = ("zh_CN", "zh_TW", "en", "de", "ja", "ko")
CONTEXT = "FloatingBallUi"
PLACEHOLDER = re.compile(r"%(?:L?[1-9][0-9]?|L?n)")
TOKEN = re.compile(
    r'(?P<comment>//[^\n]*|/\*[\s\S]*?\*/)'
    r'|(?P<raw>(?:u8|u|U|L)?R"(?P<delimiter>[^\s()\\]{0,16})\([\s\S]*?\)(?P=delimiter)")'
    r'|(?P<string>(?:u8|u|U|L)?"(?:\\[\s\S]|[^"\\])*")'
    r"|(?P<char>(?:u8|u|U|L)?'(?:\\[\s\S]|[^'\\])*')"
    r'|(?P<word>[A-Za-z_][A-Za-z_0-9]*)|(?P<space>\s+)|(?P<symbol>::|.)'
)
ESCAPES = {"a": "\a", "b": "\b", "f": "\f", "n": "\n", "r": "\r",
           "t": "\t", "v": "\v", "\\": "\\", '"': '"', "'": "'", "?": "?"}


def decode_literal(token):
    if re.match(r'(?:u8|u|U|L)?R"', token):
        opening = token.index('R"') + 2
        start = token.index("(", opening)
        delimiter = token[opening:start]
        return token[start + 1:-(len(delimiter) + 2)]
    body = token[token.index('"') + 1:-1]

    def escape(match):
        value = match.group(1)
        if value in ESCAPES:
            return ESCAPES[value]
        if value in ("\n", "\r\n"):
            return ""
        if value.startswith(("u", "U", "x")):
            return chr(int(value[1:], 16))
        if value[0] in "01234567":
            return chr(int(value, 8))
        raise ValueError(f"unsupported C++ escape: {value!r}")

    return re.sub(r"\\(\r?\n|[abfnrtv\\\"'?]|[0-7]{1,3}|x[0-9a-fA-F]+|u[0-9a-fA-F]{4}|U[0-9a-fA-F]{8}|.)",
                  escape, body)


def literal_calls(source):
    """Return (literal, line) pairs, including first-argument error helpers."""
    tokens = [(m.lastgroup, m.group(), m.start()) for m in TOKEN.finditer(source)
              if m.lastgroup not in ("comment", "space")]
    values = [token[1] for token in tokens]
    helpers = set()
    # Follow const-char* wrappers rather than hard-coding today's error strings.
    for i in range(len(tokens) - 8):
        if values[i + 1:i + 8] != ["(", "const", "char", "*", values[i + 5], ")", "{"]:
            continue
        argument = values[i + 5]
        depth = 1
        end = i + 8
        while end < len(tokens) and depth:
            depth += (values[end] == "{") - (values[end] == "}")
            end += 1
        for j in range(i + 8, end - 5):
            if values[j:j + 6] == ["UiLanguage", "::", "text", "(", argument, ")"]:
                helpers.add(values[i])
    result = []
    for i, (_, value, position) in enumerate(tokens):
        start = None
        if values[i:i + 4] == ["UiLanguage", "::", "text", "("]:
            start = i + 4
        elif value in helpers and values[i + 1:i + 2] == ["("]:
            start = i + 2
        if start is None or start >= len(tokens) or tokens[start][0] not in ("string", "raw"):
            continue
        pieces = []
        while start < len(tokens) and tokens[start][0] in ("string", "raw"):
            pieces.append(decode_literal(values[start]))
            start += 1
        if start >= len(tokens) or values[start] not in (")", ","):
            raise ValueError(f"literal translation argument is an expression at line {source.count(chr(10), 0, position) + 1}")
        result.append(("".join(pieces), source.count("\n", 0, position) + 1))
    return result


def catalog(path, locale, errors):
    try:
        root = ET.parse(path).getroot()
    except (OSError, ET.ParseError) as error:
        errors.append(f"{path.name}: {error}")
        return {}
    if root.tag != "TS" or root.get("language") != locale or root.get("sourcelanguage") != "zh_CN":
        errors.append(f"{path.name}: expected TS language={locale}, sourcelanguage=zh_CN")
    messages = {}
    seen = set()
    for context in root.findall("context"):
        name = context.findtext("name")
        if not name:
            errors.append(f"{path.name}: missing context name")
        for message in context.findall("message"):
            source = message.findtext("source")
            translation = message.find("translation")
            label = f"{path.name} / {name} / {source!r}"
            key = (name, source, message.findtext("comment") or "")
            if key in seen:
                errors.append(f"{label}: duplicate message")
            seen.add(key)
            if not source or "\ufffd" in source:
                errors.append(f"{label}: empty or broken source")
            if translation is None or translation.get("type") in ("unfinished", "vanished", "obsolete"):
                errors.append(f"{label}: missing or inactive translation")
                continue
            forms = translation.findall("numerusform")
            texts = [form.text or "" for form in forms] if forms else [translation.text or ""]
            for text in texts:
                if not text.strip() or "\ufffd" in text or any(ord(c) < 32 and c not in "\n\r\t" for c in text):
                    errors.append(f"{label}: empty or broken translation")
                if Counter(PLACEHOLDER.findall(source or "")) != Counter(PLACEHOLDER.findall(text)):
                    errors.append(f"{label}: placeholders differ: {text!r}")
                if locale == "zh_CN" and text != source:
                    errors.append(f"{label}: source Chinese must be an exact identity translation")
            messages[key] = tuple(texts)
    return messages


# This deliberately handles only ordinary command arguments, set() lists and
# list(APPEND), not CMake control flow. The configured Qt runtime test remains
# the authority for generated resource paths and locale switching.
CMAKE_TOKEN = re.compile(
    r"(?P<comment>\#\[(?P<ceq>=*)\[[\s\S]*?\](?P=ceq)\]|\#[^\n]*)"
    r'|(?P<bracket>\[(?P<beq>=*)\[[\s\S]*?\](?P=beq)\])'
    r'|(?P<quoted>"(?:\\.|[^"\\])*")|(?P<bare>[^\s()"#]+)|(?P<paren>[()])'
)
QT_OPTIONS = set("TS_FILES QM_FILES_OUTPUT_VARIABLE RESOURCE_PREFIX LRELEASE_OPTIONS "
                 "TS_OUTPUT_DIRECTORY QM_OUTPUT_DIRECTORY SOURCES SOURCE_TARGETS "
                 "MERGE_QT_TRANSLATIONS IMPORTED_TARGETS OUTPUT_TARGETS "
                 "LUPDATE_OPTIONS NO_GENERATE_PLURALS_TS_FILE NO_GLOBAL_TARGET "
                 "PREFIX BASE FILES LANGUAGES OPTIONS BIG_RESOURCES".split())


def cmake_calls(source):
    """Read command/argument lists, ignoring comments and quoted parentheses."""
    tokens = []
    for match in CMAKE_TOKEN.finditer(source):
        kind, value = match.lastgroup, match.group()
        if kind == "comment":
            continue
        if kind == "quoted":
            value = re.sub(r'\\(["\\;])', r'\1', value[1:-1])
        elif kind == "bracket":
            width = len(match.group("beq")) + 2
            value = value[width:-width]
        tokens.append((kind, value))
    i = 0
    while i + 1 < len(tokens):
        if tokens[i][0] != "bare" or tokens[i + 1] != ("paren", "("):
            i += 1
            continue
        name, args, depth = tokens[i][1].lower(), [], 1
        i += 2
        while i < len(tokens) and depth:
            kind, value = tokens[i]
            if kind == "paren":
                depth += 1 if value == "(" else -1
            if depth:
                args.append(value)
            i += 1
        yield name, args


def option(args, name):
    if name not in args:
        return []
    start = args.index(name) + 1
    end = next((i for i in range(start, len(args)) if args[i] in QT_OPTIONS), len(args))
    return args[start:end]


def compiled_inputs(root, errors):
    variables = {"CMAKE_CURRENT_SOURCE_DIR": [str(root)], "PROJECT_SOURCE_DIR": [str(root)]}
    inputs, generated, embedded, resource_names = [], set(), set(), set()

    def expand(args):
        result = []
        for arg in args:
            value = re.sub(r"\$\{([A-Za-z_][A-Za-z_0-9]*)\}",
                           lambda m: ";".join(variables.get(m[1], [m[0]])), arg)
            result.extend(part for part in value.split(";") if part)
        return result

    for name, raw in cmake_calls((root / "CMakeLists.txt").read_text(encoding="utf-8")):
        args = expand(raw)
        if name == "set" and raw:
            variables[raw[0]] = expand(raw[1:])
        elif name == "list" and len(raw) >= 2 and raw[0] == "APPEND":
            variables.setdefault(raw[1], []).extend(expand(raw[2:]))
        elif name in ("qt_add_lrelease", "qt6_add_lrelease", "qt_add_translations", "qt6_add_translations"):
            selected = option(args, "TS_FILES")
            inputs.extend(selected)
            # Symbolic outputs track the connection to Qt; Qt determines the
            # actual output directory at configure time.
            outputs = {"@qm:" + path for path in selected}
            generated.update(outputs)
            output_variable = option(raw, "QM_FILES_OUTPUT_VARIABLE")
            if output_variable:
                variables[output_variable[0]] = sorted(outputs)
            if name.endswith("add_translations") and option(args, "RESOURCE_PREFIX") == ["/i18n"]:
                embedded.update(outputs)
        elif name in ("qt_add_resources", "qt6_add_resources") and option(args, "PREFIX") == ["/i18n"]:
            embedded.update(option(args, "FILES"))
            if len(raw) >= 2:
                resource_names.add(raw[1])
    expected = {root / "translations" / f"floatingball_{locale}.ts" for locale in LOCALES}
    actual = Counter((root / path).resolve() for path in inputs)
    if actual != Counter(path.resolve() for path in expected):
        errors.append(f"compiled TS inputs must be exactly the six catalog paths; found {inputs!r}")
    if not generated or not generated.issubset(embedded):
        errors.append("Qt must embed all lrelease QM outputs under /i18n")
    loader_path = root / "src" / "core" / "ui_language.cpp"
    if not loader_path.exists():
        loader_path = root / "ui_language.cpp"
    loader = loader_path.read_text(encoding="utf-8")
    initializers = set(re.findall(r"\bQ_INIT_RESOURCE\s*\(\s*(\w+)\s*\)", loader))
    if resource_names and not resource_names.intersection(initializers):
        errors.append("loader must initialize the Qt catalog resource")
    if ":/i18n/floatingball_%1.qm" not in loader:
        errors.append("loader must load /i18n/floatingball_<locale>.qm")
    chinese = re.search(r"case QLocale::Chinese:(.*?)(?=case QLocale::|default:)", loader, re.S)
    if not chinese or 'QStringLiteral("zh_CN")' not in chinese.group(1):
        errors.append("Simplified Chinese must select the zh_CN resource catalog")


def scanner_self_test():
    source = r'''// UiLanguage::text("comment")
    const char *ignored = "UiLanguage::text(\"not a call\")";
    auto a = UiLanguage::text("one\n" /* join */ "two %L1");
    auto b = UiLanguage::text(R"tag(raw "quote" %1)tag");
    Status failure(const char *key) { return {UiLanguage::text(key)}; }
    auto c = failure("forwarded\u0020error");
    auto d = UiLanguage::text(dynamicKey);
    auto e = UiLanguage::text("ERROR");
    /* UiLanguage::text("block comment") */
    '''
    assert [text for text, _ in literal_calls(source)] == ["one\ntwo %L1", 'raw "quote" %1', "forwarded error", "ERROR"]


def catalog_self_test():
    # Exercise failure cases without temporary XML, caches or Qt tools.
    from unittest.mock import patch
    xml = '''<TS language="en" sourcelanguage="zh_CN">
      <context><name>FloatingBallUi</name>
        <message><source>键 %1 %1 %L2</source><translation>Key %1 %L2</translation></message>
        <message><source>未完成</source><translation type="unfinished">Pending</translation></message>
        <message><source>空白</source><translation> </translation></message>
        <message><source>损坏</source><translation>bad\ufffd</translation></message>
        <message><source>重复</source><translation>Duplicate</translation></message>
        <message><source>重复</source><translation>Duplicate</translation></message>
      </context></TS>'''
    failures = []
    with patch.object(ET, "parse", return_value=ET.ElementTree(ET.fromstring(xml))):
        catalog(Path("in-memory.ts"), "en", failures)
    assert len(failures) == 5, failures
    assert any("duplicate message" in failure for failure in failures)
    assert any("placeholders differ" in failure for failure in failures)
    identity = ET.fromstring('<TS language="zh_CN" sourcelanguage="zh_CN"><context><name>FloatingBallUi</name><message><source>源文</source><translation>非源文</translation></message></context></TS>')
    with patch.object(ET, "parse", return_value=ET.ElementTree(identity)):
        failures = []
        catalog(Path("identity.ts"), "zh_CN", failures)
    assert len(failures) == 1 and "identity" in failures[0], failures


def wiring_self_test():
    from unittest.mock import patch
    cmake = '''# qt_add_lrelease(TS_FILES translations/ignored.ts)
    set(catalogs %s)
    qt_add_lrelease(TS_FILES ${catalogs} QM_FILES_OUTPUT_VARIABLE compiled)
    qt_add_resources(any-target any_catalogs PREFIX "/i18n"
      BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${compiled})''' % " ".join(
          f'"${{CMAKE_CURRENT_SOURCE_DIR}}/translations/floatingball_{locale}.ts"' for locale in LOCALES)
    loader = '''Q_INIT_RESOURCE(any_catalogs)
      case QLocale::Chinese: return QStringLiteral("zh_CN");
      default: return QStringLiteral("en");
      ":/i18n/floatingball_%1.qm"'''

    def read(path, **_):
        return cmake if path.name == "CMakeLists.txt" else loader

    with patch.object(Path, "read_text", read):
        failures = []
        compiled_inputs(ROOT, failures)
        assert not failures, failures
        cmake = cmake.replace("floatingball_zh_CN.ts", "other_zh_CN.ts")
        compiled_inputs(ROOT, failures)
        assert len(failures) == 1 and "six catalog paths" in failures[0], failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalogs-only", action="store_true", help="skip CMake/resource wiring checks")
    args = parser.parse_args()
    scanner_self_test()
    catalog_self_test()
    wiring_self_test()
    errors = []
    expected_paths = {ROOT / "translations" / f"floatingball_{locale}.ts" for locale in LOCALES}
    actual_paths = set((ROOT / "translations").glob("floatingball_*.ts"))
    if actual_paths != expected_paths:
        errors.append(f"expected six current catalogs; missing={expected_paths - actual_paths}, extra={actual_paths - expected_paths}")
    catalogs = {locale: catalog(ROOT / "translations" / f"floatingball_{locale}.ts", locale, errors)
                for locale in LOCALES}
    for locale, messages in catalogs.items():
        if set(messages) != set(catalogs["zh_CN"]):
            errors.append(f"{locale}: context/source/comment keys do not mirror zh_CN exactly")
    references = defaultdict(list)
    scanned_files = 0
    for path in sorted(ROOT.rglob("*")):
        if path.suffix not in (".cpp", ".cc", ".cxx", ".mm", ".m", ".h", ".hh", ".hpp", ".hxx"):
            continue
        relative = path.relative_to(ROOT)
        if any(part.startswith(".") or part in ("tests", "build", "vendor", "third_party", "external") for part in relative.parts):
            continue
        try:
            literals = literal_calls(path.read_text(encoding="utf-8"))
        except ValueError as error:
            errors.append(f"{relative}: {error}")
            continue
        scanned_files += 1
        for source, line in literals:
            references[source].append(f"{relative}:{line}")
    for source, locations in sorted(references.items()):
        for locale, messages in catalogs.items():
            if (CONTEXT, source, "") not in messages:
                errors.append(f"{locale}: missing {source!r} used at {', '.join(locations)}")
    if not args.catalogs_only:
        compiled_inputs(ROOT, errors)
    print(f"Scanned {len(references)} unique literal keys across {scanned_files} source files")
    if errors:
        for error in errors:
            print(f"FAIL: {error}", file=sys.stderr)
        return 1
    mode = "catalog contents (CMake/resource wiring not checked)" if args.catalogs_only else "six compiled-catalog inputs and source coverage"
    print(f"PASS: {mode}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
