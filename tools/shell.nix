# tools/ altındaki ölçüm ve denetim betikleri için: görünmeyen ekran, pencereye olay gönderen Python, örnekleyici.
{ pkgs ? import <nixpkgs> {} }:
pkgs.mkShell {
  VAKIT_PROFILER = "${pkgs.gperftools}/lib/libprofiler.so";
  buildInputs = [ pkgs.glfw pkgs.xorg-server pkgs.mesa pkgs.gdb pkgs.clang-tools (pkgs.python3.withPackages (p: [ p.xlib p.numpy ])) ];
}
