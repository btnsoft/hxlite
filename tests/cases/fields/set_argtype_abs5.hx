abstract H(String) from String { @:from public static function fromInt(i:Int):H return (i + 10) + ''; }
abstract C(Int) { public var h(get,set):H; function get_h():H return null; function set_h(f:Any):H { trace(f); return null; } public function new() this = 1; }
class Main { static function main() { var c = new C(); c.h = 20; } }
