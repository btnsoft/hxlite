class C { var x(default, set):Int; function set_x(v:Float):Int { trace(v); return 1; } public function new() { x = 1.5; this.x = 2.5; } }
class Main { static function main() { new C(); } }
