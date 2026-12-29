class C { public static var x(default, set):Int = 0; static function set_x(v:Dynamic):Int { trace(v); return 1; } }
class Main { static function main() { C.x = "a"; var z = C.x = "b"; trace(z); $type(C.x = "c"); } }
