{
  description = "Development environment for PebbleOS";

  inputs = {
    nixpkgs.url = "github:nixos/nixpkgs/nixos-26.05";
  };

  outputs =
    { self, nixpkgs }:
    let
      sdkVersion = "0.1.19";
      sdkBundles = {
        aarch64-darwin = {
          osArch = "darwin-aarch64";
          sha256 = "b0408e07c8e1a60193f6a32cc2863c6a529b155d1ea098d14b263d412ec5fa4a";
        };
        aarch64-linux = {
          osArch = "linux-aarch64";
          sha256 = "5bdaa595e2c7d60b0ff5ce76e5665213864db71295c650a15fd77ea54b7f6320";
        };
        x86_64-linux = {
          osArch = "linux-x86_64";
          sha256 = "c07a011e9646a96e63d7341aabec9442dbed1e24cb3e9feabd3ecbad0fc130c1";
        };
      };
      forSupportedSystems = nixpkgs.lib.genAttrs (builtins.attrNames sdkBundles);
      requirementsHash = builtins.hashString "sha256" (
        builtins.concatStringsSep "\n" (map builtins.readFile [
          ./requirements.txt
          ./tools/libs/pbl-cli/pyproject.toml
          ./tools/libs/pbl-console/pyproject.toml
          ./tools/libs/pebble-loghash/pyproject.toml
        ])
      );
    in
    {
      devShells = forSupportedSystems (
        system:
        let
          pkgs = import nixpkgs { inherit system; };
          bundle = sdkBundles.${system};
          pebbleos-sdk = pkgs.stdenv.mkDerivation {
            pname = "pebbleos-sdk";
            version = sdkVersion;
            src = pkgs.fetchurl {
              url = "https://github.com/coredevices/PebbleOS-SDK/releases/download/v${sdkVersion}/pebbleos-sdk-${sdkVersion}-${bundle.osArch}.tar.gz";
              sha256 = bundle.sha256;
            };

            nativeBuildInputs = pkgs.lib.optionals pkgs.stdenv.isLinux [
              pkgs.autoPatchelfHook
            ];
            buildInputs = pkgs.lib.optionals pkgs.stdenv.isLinux (with pkgs; [
              # toolchain host binaries
              ncurses6
              libxcrypt-legacy
              xz
              zstd
              # qemu-pebble host binaries
              glib
              pixman
              zlib
              stdenv.cc.cc.lib
              SDL2
              libpng
              alsa-lib
              libpulseaudio
              # sftool host binary
              systemdLibs
            ]);

            dontConfigure = true;
            dontBuild = true;
            dontStrip = true;

            installPhase = ''
              runHook preInstall
              bash install.sh --prefix "$out" --defaults --force
              # Surface every SDK binary under $out/bin so PATH inclusion picks them up.
              mkdir -p "$out/bin"
              for d in arm-pebbleos-eabi/bin riscv64-pebbleos-elf/bin qemu/bin sftool; do
                [ -d "$out/$d" ] || continue
                for f in "$out/$d"/*; do
                  [ -f "$f" ] && [ -x "$f" ] && ln -sf "$f" "$out/bin/$(basename "$f")"
                done
              done
              runHook postInstall
            '';
          };
        in
        {
          default = pkgs.mkShellNoCC {
            PEBBLEOS_SDK_ROOT = "${pebbleos-sdk}";
            hardeningDisable = [ "fortify" ]; # the firmware is built unoptimized
            packages = with pkgs; [
              pebbleos-sdk
              ccache
              cmake
              dash
              dtc
              gettext
              git
              librsvg
              nodejs
              openocd
              protobuf
              python313
              meson
              ninja
              pkg-config
              # Applications in Rust; rustup installs rust-toolchain.toml.
              rust-bindgen
              rustup
              uv
              # Host compiler for Moddable and tests; x86 Linux tests need multilib.
              (if stdenv.isLinux && stdenv.hostPlatform.isx86_64 then clang_multi else clang)
            ] ++ lib.optionals stdenv.isLinux [
              gcc
            ];
            buildInputs = with pkgs; [
              # Native board window
              SDL2
            ] ++ lib.optionals stdenv.isDarwin [
              apple-sdk
            ] ++ lib.optionals stdenv.isLinux [
              # Required for Moddable build
              glib
              gtk3
            ];
            shellHook = ''
              # Moddable's launcher recipes need echo to expand backslash escapes.
              export MAKEFLAGS="''${MAKEFLAGS:+$MAKEFLAGS }SHELL=${pkgs.dash}/bin/dash"

              export VENV_DIR=".venv"
              if [ ! -f "$VENV_DIR/pyvenv.cfg" ]; then
                uv venv --python ${pkgs.python313.interpreter} "$VENV_DIR" || exit 1
              fi
              source "$VENV_DIR/bin/activate" || exit 1

              # Refresh only when requirements or editable package metadata change.
              requirements_stamp="$VENV_DIR/.requirements.sha256"
              if [ "${requirementsHash}" != "$(cat "$requirements_stamp" 2>/dev/null)" ]; then
                uv pip install --python "$VENV_DIR/bin/python" -r requirements.txt || exit 1
                printf '%s\n' "${requirementsHash}" > "$requirements_stamp"
              fi
            '';
          };
        }
      );
    };
}
