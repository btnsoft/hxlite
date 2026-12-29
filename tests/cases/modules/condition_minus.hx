class Main {
	static function main() {
		trace(#if (nope == - -1) "a" #else "b" #end);
		trace(#if (- - -1.5 < 0) "a" #else "b" #end);
		trace(#if (- -1 == 1) "a" #else "b" #end);
	}
}
