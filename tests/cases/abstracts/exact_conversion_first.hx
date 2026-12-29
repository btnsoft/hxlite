abstract Either<A, B>(Dynamic) from A from B to A to B {
	static public function flip<A, B, X:Either<A, B>, Y:Either<A, B>>(e:Either<X, Y>):Either<B, A>
		return untyped e;
}
class Main {
	static function main() {
		var v:Either<String, Int> = 2;
		var w:Either<Int, String> = Either.flip(v);
		trace(w);
	}
}
