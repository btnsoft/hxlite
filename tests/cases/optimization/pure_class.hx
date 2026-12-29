@:pure class P { public function new() { trace("new"); } public function f() { trace("f"); return 1; } }
class Main { static function main() { new P(); var p = new P(); p.f(); p.f() + 1; trace("end"); } }
