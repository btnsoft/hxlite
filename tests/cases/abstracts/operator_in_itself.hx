abstract M(Int) from Int to Int {
	@:op(-A) static function n(a:M):M return -a;
	@:op(~A) function c():M return ~(abstract:M);
	@:op(A++) inline function f():M { var x:M = this; x++; this = x; return x; }
}
class Main { static function main() { var m:M = 4; trace(-m, ~m); m++; trace(m); } }
