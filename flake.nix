{
  description = "Mobius demo - particle physics on curved surfaces, in the browser";

  # The tools come from Mobius's flake (Emscripten, the libraries built for
  # the web, its WebGPU, Node, Chromium); the sources from the submodule.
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
      in
      {
        devShells.default = pkgs.mkShell {
          inputsFrom = [ shell ];
          inherit (shell)
            GC_WASM
            PUGIXML_WASM
            EIGEN_INCLUDE
            GLM_INCLUDE
            EMDAWNWEBGPU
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
