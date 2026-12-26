#include "capturecommands.h"
#include <QLocale>
#include <cstring>

namespace CaptureCommands {
QString text(const char *key)
{
    // Feature-local strings also work when no application translator is installed.
    // Columns: English, Traditional Chinese, German, Japanese, Korean, Simplified Chinese.
    static const struct { const char *key; const char *values[6]; } strings[] = {
        {"title", {"Screenshot & recording commands", "截圖與錄影指令", "Befehle für Screenshot und Aufnahme", "スクリーンショットと録画のコマンド", "스크린샷 및 녹화 명령", "截图与录屏命令"}},
        {"screenshot", {"Screenshot", "截圖", "Screenshot", "スクリーンショット", "스크린샷", "截图"}},
        {"recording", {"Screen recording", "螢幕錄影", "Bildschirmaufnahme", "画面録画", "화면 녹화", "录屏"}},
        {"executable", {"Executable (absolute path)", "執行檔（絕對路徑）", "Programm (absoluter Pfad)", "実行ファイル（絶対パス）", "실행 파일 (절대 경로)", "可执行文件（绝对路径）"}},
        {"native", {"Empty: use native tool", "留空：使用系統工具", "Leer: Systemwerkzeug verwenden", "空欄：標準ツールを使用", "비워 두면 기본 도구 사용", "留空：使用系统工具"}},
        {"browse", {"Browse…", "瀏覽…", "Durchsuchen…", "参照…", "찾아보기…", "浏览…"}},
        {"arguments", {"Arguments (JSON string array)", "參數（JSON 字串陣列）", "Argumente (JSON-Zeichenfolgenarray)", "引数（JSON 文字列配列）", "인수 (JSON 문자열 배열)", "参数（JSON 字符串数组）"}},
        {"hint", {"Example: [\"--region\",\"file with spaces.png\"]. Passed literally; no shell expansion. Leave the path empty for native defaults.", "範例：[\"--region\",\"含空格的檔名.png\"]。參數直接傳入，不經 shell 展開。路徑留空使用系統預設工具。", "Beispiel: [\"--region\",\"Datei mit Leerzeichen.png\"]. Wörtliche Übergabe ohne Shell-Erweiterung. Leerer Pfad verwendet das Systemwerkzeug.", "例：[\"--region\",\"空白を含む名前.png\"]。シェル展開せず、そのまま渡します。パスが空欄なら標準ツールを使います。", "예: [\"--region\",\"공백 있는 파일.png\"]. 셸 확장 없이 그대로 전달합니다. 경로를 비우면 기본 도구를 사용합니다.", "示例：[\"--region\",\"含空格的文件.png\"]。参数直接传入，不经 shell 展开。路径留空使用系统默认工具。"}},
        {"reset", {"Use native default", "使用系統預設", "Systemstandard verwenden", "標準に戻す", "기본 도구로 재설정", "使用系统默认"}},
        {"invalidPath", {"Choose an existing executable file using its absolute path.", "請選擇現有執行檔，並使用絕對路徑。", "Wählen Sie eine vorhandene ausführbare Datei mit absolutem Pfad.", "既存の実行可能ファイルを絶対パスで指定してください。", "기존 실행 파일의 절대 경로를 지정하세요.", "请选择现有的可执行文件，并使用绝对路径。"}},
        {"invalidArgs", {"Arguments must be a JSON array of strings without NUL characters.", "參數須為 JSON 字串陣列，且不可含 NUL 字元。", "Argumente müssen ein JSON-Array aus Zeichenfolgen ohne NUL-Zeichen sein.", "引数は NUL 文字を含まない JSON 文字列配列にしてください。", "인수는 NUL 문자가 없는 JSON 문자열 배열이어야 합니다.", "参数须为 JSON 字符串数组，且不可含 NUL 字符。"}},
        {"fallback", {"Custom command unavailable; opened the native capture tool.", "自訂指令無法使用，已開啟系統擷取工具。", "Eigener Befehl nicht verfügbar; Systemwerkzeug geöffnet.", "カスタムコマンドを使用できないため、標準ツールを開きました。", "사용자 명령을 사용할 수 없어 기본 캡처 도구를 열었습니다.", "自定义命令不可用，已打开系统捕获工具。"}},
        {"fallbackFailed", {"Custom command and native capture tool could not be started.", "自訂指令與系統擷取工具皆無法啟動。", "Eigener Befehl und Systemwerkzeug konnten nicht gestartet werden.", "カスタムコマンドと標準ツールを起動できませんでした。", "사용자 명령과 기본 캡처 도구를 시작할 수 없습니다.", "自定义命令和系统捕获工具均无法启动。"}},
        {"shotUnavailable", {"No screenshot tool available. On Linux, install Spectacle or Flameshot.", "無可用截圖工具。Linux 可安裝 Spectacle 或 Flameshot。", "Kein Screenshot-Werkzeug verfügbar. Unter Linux Spectacle oder Flameshot installieren.", "スクリーンショットツールがありません。Linux では Spectacle または Flameshot をインストールしてください。", "스크린샷 도구가 없습니다. Linux에서는 Spectacle 또는 Flameshot을 설치하세요.", "无可用截图工具。Linux 可安装 Spectacle 或 Flameshot。"}},
        {"recordUnavailable", {"No screen recording tool available. On Linux, install Spectacle or OBS.", "無可用螢幕錄影工具。Linux 可安裝 Spectacle 或 OBS。", "Kein Aufnahme-Werkzeug verfügbar. Unter Linux Spectacle oder OBS installieren.", "録画ツールがありません。Linux では Spectacle または OBS をインストールしてください。", "화면 녹화 도구가 없습니다. Linux에서는 Spectacle 또는 OBS를 설치하세요.", "无可用录屏工具。Linux 可安装 Spectacle 或 OBS。"}},
    };
    const QLocale locale;
    int column = 0;
    switch (locale.language()) {
    case QLocale::Chinese: column = locale.script() == QLocale::TraditionalHanScript ? 1 : 5; break;
    case QLocale::German: column = 2; break;
    case QLocale::Japanese: column = 3; break;
    case QLocale::Korean: column = 4; break;
    default: break;
    }
    for (const auto &entry : strings)
        if (std::strcmp(entry.key, key) == 0) return QString::fromUtf8(entry.values[column]);
    return QString::fromLatin1(key);
}
} // namespace CaptureCommands
