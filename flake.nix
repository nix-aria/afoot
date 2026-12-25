{
  description = "afoot - fast, lightweight and minimalistic Wayland terminal emulator (fork of foot by sysfab)";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs =
    { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];
      forAllSystems = nixpkgs.lib.genAttrs systems;
    in
    {
      packages = forAllSystems (
        system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          inherit (pkgs) lib stdenv;

          version = "1.29.0";

          ar =
            stdenv.cc.bintools.targetPrefix
            + (
              if stdenv.cc.isClang then
                "llvm-ar"
              else if stdenv.cc.isGNU then
                "gcc-ar"
              else
                "ar"
            );

          afoot = stdenv.mkDerivation {
            pname = "afoot";
            inherit version;

            src = self;

            depsBuildBuild = [
              pkgs.pkg-config
            ];

            nativeBuildInputs = [
              pkgs.wayland-scanner
              pkgs.meson
              pkgs.ninja
              pkgs.ncurses
              pkgs.scdoc
              pkgs.pkg-config
              pkgs.python3
            ];

            buildInputs = [
              pkgs.tllist
              pkgs.wayland-protocols
              pkgs.fontconfig
              pkgs.freetype
              pkgs.pixman
              pkgs.wayland
              pkgs.libxkbcommon
              pkgs.fcft
              pkgs.utf8proc
            ];

            env.CFLAGS = "-O3";

            preConfigure = ''
              export AR="${ar}"
            '';

            mesonBuildType = "release";

            mesonFlags = [
              "-Db_lto=true"
              "-Dterminfo=enabled"
              "-Ddefault-terminfo=afoot"
              "-Dcustom-terminfo-install-location=${placeholder "terminfo"}/share/terminfo"
              "-Dsystemd-units-dir=${placeholder "out"}/lib/systemd/user"
              "-Dwerror=false"
            ];

            postInstall = ''
              moveToOutput share/afoot/themes "$themes"
            '';

            doCheck = true;
            strictDeps = true;

            outputs = [
              "out"
              "terminfo"
              "themes"
            ];

            meta = {
              description = "Fast, lightweight and minimalistic Wayland terminal emulator (fork of foot)";
              license = lib.licenses.mit;
              platforms = lib.platforms.linux;
              mainProgram = "afoot";
            };
          };

          afootclient = pkgs.runCommand "afootclient-${version}" {
            meta = {
              description = "Client for afoot terminal emulator server mode";
              license = lib.licenses.mit;
              platforms = lib.platforms.linux;
              mainProgram = "afootclient";
            };
          } ''
            mkdir -p \
              "$out/bin" \
              "$out/share/applications" \
              "$out/share/man/man1" \
              "$out/share/bash-completion/completions" \
              "$out/share/fish/vendor_completions.d" \
              "$out/share/zsh/site-functions"

            ln -s "${afoot}/bin/afootclient" "$out/bin/afootclient"
            ln -s "${afoot}/share/applications/afootclient.desktop" "$out/share/applications/afootclient.desktop"
            ln -s "${afoot}/share/man/man1/afootclient.1.gz" "$out/share/man/man1/afootclient.1.gz"
            ln -s "${afoot}/share/bash-completion/completions/afootclient" "$out/share/bash-completion/completions/afootclient"
            ln -s "${afoot}/share/fish/vendor_completions.d/afootclient.fish" "$out/share/fish/vendor_completions.d/afootclient.fish"
            ln -s "${afoot}/share/zsh/site-functions/_afootclient" "$out/share/zsh/site-functions/_afootclient"
          '';
        in
        {
          default = afoot;
          inherit afoot afootclient;
        }
      );

      devShells = forAllSystems (
        system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in
        {
          default = pkgs.mkShell {
            inputsFrom = [ self.packages.${system}.afoot ];
          };
        }
      );
    };
}
