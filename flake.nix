{
  description = "Mobius demo - particle physics on curved surfaces, in the browser";

  # The tools come from Mobius's flake (Emscripten, the libraries built for
  # the web, Node), Chromium for the checks from here; the sources from the
  # submodule.
  inputs = {
    mobius.url = "github:GerhardMe/mobius";
    nixpkgs.follows = "mobius/nixpkgs";
    flake-utils.follows = "mobius/flake-utils";
  };

  outputs =
    {
      self,
      mobius,
      nixpkgs,
      flake-utils,
    }:
    flake-utils.lib.eachDefaultSystem (
      system:
      let
        pkgs = nixpkgs.legacyPackages.${system};
        shell = mobius.devShells.${system}.default;
        # The site built by Nix (make, as in the dev shell, without its
        # tools for checking: no Chromium on the server): Mobius from this
        # flake's input (flake.lock: keep it at the submodule's commit),
        # Emscripten's cache copied out of the store (it writes there).
        site = pkgs.stdenv.mkDerivation {
          pname = "mobius-demo-site";
          version = "0";
          src = self;
          nativeBuildInputs = [
            pkgs.emscripten
            pkgs.gnumake
          ];
          inherit (shell)
            GC_WASM
            PUGIXML_WASM
            EIGEN_INCLUDE
            GLM_INCLUDE
            ;
          configurePhase = ''
            export EM_CACHE=$TMPDIR/em-cache
            mkdir -p $EM_CACHE
            cp -r ${pkgs.emscripten}/share/emscripten/cache/. $EM_CACHE
            chmod -R u+w $EM_CACHE
            rm -rf mobius
            cp -r ${mobius} mobius
            chmod -R u+w mobius
          '';
          buildPhase = "make -j$NIX_BUILD_CORES MOBIUS=mobius";
          installPhase = "cp -r build/site $out";
        };
        # The site served (tools/serve.mjs: the headers that make the page
        # cross-origin isolated), on 127.0.0.1 at the port given (4323).
        serve = pkgs.writeShellApplication {
          name = "mobius-demo-serve";
          runtimeInputs = [ pkgs.nodejs ];
          text = ''exec node ${./tools/serve.mjs} ${site} "''${1:-4323}"'';
        };
      in
      {
        packages = {
          inherit site serve;
          default = serve;
        };

        devShells.default = pkgs.mkShell {
          inputsFrom = [ shell ];
          # Chromium to run the page headless (tools/shot.sh, the .mjs checks).
          packages = [ pkgs.chromium ];
          inherit (shell)
            GC_WASM
            PUGIXML_WASM
            EIGEN_INCLUDE
            GLM_INCLUDE
            ;
          shellHook = shell.shellHook + ''
            echo ""
            echo "Mobius demo:"
            echo "  make          the site (build/site/)"
            echo "  make serve    it on http://localhost:8000/, reloading itself on each build"
          '';
        };
      }
    );
}
