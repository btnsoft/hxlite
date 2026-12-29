@:autoBuild(M.first())
class Base {
	public function new() {}
}

@:build(M.second())
@:genericBuild(M.gen())
class Gen<T> extends Base {
	public var v:T;

	public function own() return 1;
}

@:build(M.drop())
@:genericBuild(M.gen())
class Drop<T> {
	public function own() return 1;
}

@:genericBuild(M.gen())
class Plain<T> {
	public function own() return 1;
}

class Main {
	static function main() {
		var a:Gen<Int> = 1, b:Drop<Int> = 2, c:Plain<Int> = 3, d:Gen<String> = 4;
		Sys.println(a + b + c + d);
	}
}
