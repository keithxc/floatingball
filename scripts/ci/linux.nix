# Keep evidence and its toolchain references out of the exported runtime closure.
let
  flake = builtins.getFlake (toString ../..);
  package = flake.packages.x86_64-linux.default;
  pkgs = flake.inputs.nixpkgs.legacyPackages.x86_64-linux;
  testFonts = pkgs.makeFontsConf {
    fontDirectories = [ pkgs.dejavu_fonts pkgs.noto-fonts-cjk-sans ];
  };
in package.overrideAttrs (_: {
  outputs = [ "out" "checks" ];
  doCheck = true;
  checkPhase = ''
    runHook preCheck
    export HOME="$TMPDIR/floatingball-test-home"
    export FONTCONFIG_FILE="${testFonts}"
    test -x /bin/sh
    test -r "$FONTCONFIG_FILE"
    mkdir -p "$HOME" "$checks/share/floatingball-ci"
    evidence="$checks/share/floatingball-ci"
    ctest --show-only=json-v1 > "$evidence/inventory.json"
    QT_QPA_PLATFORM=offscreen ctest --output-on-failure --no-tests=error --timeout 240 \
      --output-junit "$evidence/ctest.xml"
    compilerFiles=(CMakeFiles/*/CMakeCXXCompiler.cmake)
    test "''${#compilerFiles[@]}" -eq 1
    compilerFile="''${compilerFiles[0]}"
    compilerId=$(sed -n 's/^set(CMAKE_CXX_COMPILER_ID "\([^"]*\)")$/\1/p' "$compilerFile")
    compilerVersion=$(sed -n 's/^set(CMAKE_CXX_COMPILER_VERSION "\([^"]*\)")$/\1/p' "$compilerFile")
    cmakeVersion=$(basename "$(dirname "$compilerFile")")
    qtVersion=$(qmake -query QT_VERSION)
    test -n "$compilerId" && test -n "$compilerVersion"
    printf 'compiler_id=%s\ncompiler_version=%s\ncmake=%s\nqt=%s\n' \
      "$compilerId" "$compilerVersion" "$cmakeVersion" "$qtVersion" > "$evidence/toolchain.txt"
    runHook postCheck
  '';
})
