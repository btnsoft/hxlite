class C { public var s(get, set):String; function get_s() return "g"; function set_s(v:Dynamic):String { trace(v); return "r"; } public function new() {} }
class Main { static function main() { var c = new C(); c.s = 5; c.s += 1; trace(c.s = null); } }
