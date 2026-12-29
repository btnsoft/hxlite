abstract C(Int) { public var h(get,set):Int; function get_h() return 1; function set_h(f:Float):Int { trace(f); return 3; } public function new() this = 1; }
class Main { static function main() { var c = new C(); trace(c.h = 20.5); } }
