class C { public var x(default, set):Int = 0; function set_x(v:Float):Int return x = Std.int(v); public function new() {} }
class Main { static function main() { var c = new C(); c.x = 2.7; trace(c.x); } }
