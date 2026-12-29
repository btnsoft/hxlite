abstract M(Int) from Int {
	@:op(A ^ B) static function p(a:M, n:Int):M return n == 0 ? a : (a ^ (n - 1));
}
class Main { static function main() {} }
