typedef Foo = {x:Int, ?y:Int, ?z:Int};

abstract Bar(Foo) from Foo {
	public var x(get, never):Int;

	function get_x()
		return this.x;

	@:from static function fromX(value:{x:Int, ?y:Int}):Bar
		return {x: 1, y: 0, z: 0};
}

abstract A(Int) {
	public function new(v)
		this = v;

	@:to function i():Int {
		trace("i");
		return this;
	}

	@:to function f():Float {
		trace("f");
		return this;
	}

	@:to function s():String {
		trace("s");
		return "" + this;
	}
}

abstract B(String) from String {
	@:from static function f(v:Float):B {
		trace("from Float");
		return "f" + v;
	}

	@:from static function i(v:Int):B {
		trace("from Int");
		return "i" + v;
	}

	public function str()
		return this;
}

abstract Holder<T>(Array<T>) {
	public function new(a)
		this = a;

	// the result type is only known once this body has been typed
	@:to public function toArray()
		return this.copy();
}

class Main {
	static function main() {
		var b:Bar = {x: 0, y: null};
		trace(b.x);
		b = {x: 0};
		trace(b.x);
		b = {x: 0, y: 1};
		trace(b.x);
		b = {x: 0, z: 3};
		trace(b.x);
		b = {x: 0, y: null, z: null};
		trace(b.x);
		var a = new A(1);
		var f:Float = a;
		trace(f);
		var i:Int = a;
		trace(i);
		var c:B = 1;
		trace(c.str());
		c = 1.5;
		trace(c.str());
		c = "x";
		trace(c.str());
		var it:Iterable<Int> = new Holder([1, 2]);
		for (x in it)
			trace(x);
	}
}
