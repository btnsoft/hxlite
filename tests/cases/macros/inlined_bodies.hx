class Main {
	static function use(x:Dynamic) {}

	static inline function add(a:Int, b:Int = 5)
		return a * b + b;

	static inline function twice(s:String = "q"):Void
		use(s + s);

	static function plain(n:Int) {
		use(add(1, n));
		use(add(1));
		twice();
		twice("z");
	}

	static function nullable(n:Null<Int>, s:Null<String>) {
		use(add(1, n));
		twice(s);
	}

	static function main() {
		Sys.println(M.show("plain"));
		Sys.println(M.show("nullable"));
	}
}
