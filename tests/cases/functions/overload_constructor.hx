extern class A {
	overload function new(a:String):Void;
	overload function new(a:Int):Void;
}

class Main {
	static function main() {
		if (Math.random() > 2)
			new A(1);
	}
}
