@a(1) class A { public static var x = 1; public static function f() {} }
class B { @b var y = 1; }
class C { public static var z = 1; }
@e enum E { @p P; Q(x:Int); }
class Main {
	static function main() {
		for (c in ([A, B, C, E] : Array<Dynamic>)) {
			Sys.println(Reflect.fields(c));
			Sys.println(Reflect.hasField(c, "__meta__") + " " + Reflect.field(c, "__meta__"));
		}
		Sys.println(Reflect.hasField(E, "Q") + " " + Reflect.hasField(E, "R"));
		Sys.println((B : Dynamic).__meta__.fields.y);
	}
}
