{
  description = "Touch-first desktop floating ball (Xiaomi Mi 5 Quick Ball + fooView Crosshair)";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/151fa4e8ddfdd8dd25d945ad94ed54a13de9f6e4";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-darwin" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f (import nixpkgs { inherit system; }));
    in {
      packages = forAllSystems (pkgs:
        let
          isLinux = pkgs.stdenv.hostPlatform.isLinux;
        in {
          default = pkgs.stdenv.mkDerivation {
            pname = "floatingball";
            version = "0.4.0";
            src = pkgs.lib.cleanSourceWith {
              src = ./.;
              filter = path: type: pkgs.lib.cleanSourceFilter path type
                && builtins.baseNameOf path != "build"
                && builtins.baseNameOf path != "android";
            };
            nativeBuildInputs = [ pkgs.cmake pkgs.pkg-config pkgs.python3 pkgs.qt6.wrapQtAppsHook ];
            buildInputs = [
              pkgs.qt6.qtbase
              pkgs.qt6.qttools
              pkgs.qt6.qtimageformats
            ] ++ pkgs.lib.optionals isLinux [
              pkgs.qt6.qtwayland
              pkgs.dbus
              pkgs.kdePackages.layer-shell-qt
              pkgs.libxcb
            ];
            cmakeFlags = [ "-DFLOATINGBALL_BUILD_TESTS=ON" ]
              ++ pkgs.lib.optionals pkgs.stdenv.hostPlatform.isDarwin [ "-DFLOATINGBALL_NATIVE_APP_ICON=OFF" ];
            qtWrapperArgs = pkgs.lib.optionals isLinux [
              "--prefix" "PATH" ":" "${pkgs.lib.makeBinPath [ pkgs.wireplumber pkgs.pulseaudio pkgs.dbus pkgs.wtype pkgs.wl-clipboard pkgs.xdotool ]}"
              "--prefix" "XDG_DATA_DIRS" ":" "${pkgs.kdePackages.breeze-icons}/share:${pkgs.hicolor-icon-theme}/share"
            ];
            preConfigure = ''
              cmakeDir="$PWD"
              cmakeBuildDir="$TMPDIR/floatingball-build.noindex"
            '';
            doCheck = true;
            checkPhase = ''
              runHook preCheck
              export HOME="$TMPDIR/floatingball-test-home"
              mkdir -p "$HOME"
              ${pkgs.lib.optionalString isLinux ''
                mkdir -p "$TMPDIR/fc-cache"
                cat > "$TMPDIR/fonts.conf" << 'EOF'
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">
<fontconfig>
  <dir>${pkgs.noto-fonts}/share/fonts/noto</dir>
  <dir>${pkgs.source-han-sans}/share/fonts</dir>
  <dir>${pkgs.dejavu_fonts}/share/fonts</dir>
  <cachedir>__FC_CACHE__</cachedir>
  <include>${pkgs.fontconfig.out}/etc/fonts/conf.d</include>
  <alias><family>sans-serif</family><prefer><family>Noto Sans</family><family>Source Han Sans SC</family><family>DejaVu Sans</family></prefer></alias>
  <alias><family>Sans Serif</family><prefer><family>Noto Sans</family><family>Source Han Sans SC</family><family>DejaVu Sans</family></prefer></alias>
</fontconfig>
EOF
                substituteInPlace "$TMPDIR/fonts.conf" --replace-fail '__FC_CACHE__' "$TMPDIR/fc-cache"
                export FONTCONFIG_FILE="$TMPDIR/fonts.conf"
              ''}
              ctest_args=(--output-on-failure -j "$NIX_BUILD_CORES")
              if [ "$(uname -s)" = "Linux" ] && [ "$(stat -c %u / 2>/dev/null || echo 0)" != "0" ]; then
                echo "Nix user-namespace sandbox detected (root uid != 0); skipping root-ownership tests single-instance-ipc and package-security"
                ctest_args+=(-E '^(single-instance-ipc|package-security)$')
              elif [ "$(uname -s)" = "Darwin" ] && [ -n "''${NIX_BUILD_TOP:-}" ]; then
                echo "Nix macOS sandbox detected; skipping host-volume packaging test package-security"
                ctest_args+=(-E '^package-security$')
              fi
              QT_QPA_PLATFORM=offscreen ctest "''${ctest_args[@]}"
              runHook postCheck
            '';
            postInstall = pkgs.lib.optionalString pkgs.stdenv.hostPlatform.isDarwin ''
              mkdir -p "$out/Applications"
              if [ -d "$out/FloatingBall.app" ]; then
                mv "$out/FloatingBall.app" "$out/Applications/FloatingBall.app"
                ln -s Applications/FloatingBall.app "$out/FloatingBall.app"
              fi
            '';
            postFixup = pkgs.lib.optionalString pkgs.stdenv.hostPlatform.isDarwin ''
              mkdir -p "$out/bin"
              ln -sf ../Applications/FloatingBall.app/Contents/MacOS/FloatingBall "$out/bin/FloatingBall"
            '';
            meta = {
              description = "Touch-first desktop floating ball (Xiaomi Mi 5 Quick Ball + fooView Crosshair)";
              homepage = "https://github.com/keithxc/floatingball";
              license = {
                fullName = "GNU General Public License v3.0 + NO CLAUDE Exclusion";
                shortName = "GPL-3.0-No-Claude";
                spdxId = "LicenseRef-GPL-3.0-No-Claude";
                url = "https://github.com/keithxc/floatingball/blob/main/LICENSE";
                redistributable = true;
              };
              mainProgram = "FloatingBall";
              platforms = systems;
            };
          };
        });

      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          inputsFrom = [ self.packages.${pkgs.stdenv.hostPlatform.system}.default ];
        };
      });
    };
}
