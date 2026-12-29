class Base {
	public var n:Int;
	public function new(n:Int, ?name:String, step = 4) this.n = n + step;
}

class Plain extends Base {}

class Filled extends Plain {
	public var list:Array<Int> = [1];
}

class Box<T> {
	public var value:T;
	public function new(value:T) this.value = value;
}

class Number extends Box<Int> {}

class Empty {
	public function new() {}
}

class After extends Empty {
	public var j = 7;
}

class Main {
	static function main() {
		for (line in M.constructors(Plain, Filled, Number, After))
			Sys.println(line);
		Sys.println(new Filled(1).n + " " + new Filled(1).list + " " + new Number(3).value + " " + new After().j);
	}
}
