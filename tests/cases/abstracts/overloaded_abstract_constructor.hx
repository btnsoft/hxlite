abstract V<T>(Array<T>) { extern overload public inline function new(n:Int) { this = []; } extern overload public inline function new(n:Int, v:T):V<T> { this = [v]; go(); } function go() {} public function s() return "" + this; }
class Main { static function main() { trace(new V(1, 2).s()); trace(new V<Int>(1).s()); } }
