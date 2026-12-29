/* only some shapes of @:op declare an operator, the others are silently left alone */
abstract M(Int) from Int to Int {
	@:op(A -> B) static function arrow(a:M, b:M):M return a;
	@:op(1) static function one(a:M):M return a;
	@:op(A + B) static function add(a:M, b:M):M return (a : Int) * 10 + (b : Int);
}

class Main {
	static function main() {
		var m:M = 3;
		trace(m + (4 : M));
	}
}
