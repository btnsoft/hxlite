class P { public function new() {} } class Q extends P {}
class C { public var x(default, set):Q; function set_x(v:P):Q { trace(v); return null; } public function new() {} }
class Main { static function main() { var c = new C(); c.x = new P(); } }
