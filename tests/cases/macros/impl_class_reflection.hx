class Main { static function main() trace(1); }
/** doc */
@:forward @:using(StringTools) @:native("zz") abstract A(Int) { public static var s = 1; public function f() return 1; }
@:coreType abstract C {}
@:coreType abstract C2 { static function g() {} }
private abstract P<T>(Array<T>) { public function new() this = []; }
function mf() {}
