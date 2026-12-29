class C { public var s(get, set):Dynamic; function get_s() return null; public function set_s(v = "a") return null; public function new() {} }
class Main { macro static function ts(e) return macro $v{""+haxe.macro.Context.typeof(e)}; static function main() { trace(ts(new C().set_s)); } }
