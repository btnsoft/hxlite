class Main {
	static inline var A = switch 1 { case x if (Std.random(2) > 5): 1; case _: 2; }
	static function main() trace(A);
}
