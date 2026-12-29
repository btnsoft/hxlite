class Red {} class Blue {}
class Main {
 static function choose(c:Class<Dynamic>, flag:Bool) return switch c {
  case Red if (flag): "guard";
  case Blue: "blue";
  case Red: "red";
  default: "other";
 }
 static function main() Sys.println([choose(Red,true),choose(Red,false),choose(Blue,true)]);
}
