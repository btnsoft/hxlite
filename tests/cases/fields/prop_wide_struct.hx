class C { public var x(default, set):{a:Int}; function set_x(v:{a:Int, ?b:Int}):{a:Int} { trace(v.b); return v; } public function new() { } }
class Main { static function main() { new C().x = {a:1, b:2}; } }
