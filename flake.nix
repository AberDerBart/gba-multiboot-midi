{
  inputs = {
  };

  outputs = { self, nixpkgs }:
    let
      pkgs = import nixpkgs {
        system = "x86_64-linux";
      };
      pico-sdk-full = pkgs.pico-sdk.override {
        withSubmodules = true;
      };
    in
    {
      packages.x86_64-linux.elf2uf2-rs = pkgs.callPackage ./elf2uf2.nix { };
      
      packages.x86_64-linux.gba-config = pkgs.buildGo127Module {
        pname = "gba-synth-config";
        version = "0.1.0";
        src = ./tools/config-go;
        vendorHash = "sha256-IgeCaSAZrgmA8csZboxZ3HyaQSqjrZSc8/70AlqEFbs=";
        # the binary is named after the Go module ("config")
        postInstall = ''
          mv $out/bin/config $out/bin/gba-synth-config
        '';
        meta.mainProgram = "gba-synth-config";
      };

      devShell.x86_64-linux = pkgs.mkShell {
        nativeBuildInputs = [
          pkgs.openocd-rp2040
          pkgs.go
        ];
        buildInputs = [
          pkgs.protobuf

          pkgs.protoc-gen-go

          pkgs.cmake
          pkgs.git
          pkgs.gcc-arm-embedded
          pkgs.nanopb
          pico-sdk-full
          
          pkgs.rtmidi
          pkgs.alsa-utils
          pkgs.minicom

          pkgs.yarn
          pkgs.protoc-gen-es

          (pkgs.python3.withPackages(ps: [
            ps.pyserial
            ps.autopep8
            ps.protobuf
          ]))
        ];

        PICO_SDK_PATH = "${pico-sdk-full}/lib/pico-sdk";
        NANOPB_SRC = "${pkgs.nanopb.src}";
      };
    };
}
