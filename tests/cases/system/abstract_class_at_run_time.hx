@:keep
abstract Meters(Int) {
	public static var made = 0;

	public var twice(get, never):Int;

	public inline function new(v:Int) {
		this = v;
		made++;
	}

	function get_twice():Int
		return this * 2;

	public function times(n:Int):Int
		return this * n;

	public static function parse(s:String):Int
		return Std.parseInt(s);
}

/* Code that knows only the name finds the functions of an abstract in a class. */
class Main {
	static function main() {
		var type = Type.resolveClass("_Main.Meters_Impl_");
		Sys.println(type + " " + Type.getClassName(type) + " " + Type.typeof(type));
		var names = Type.getClassFields(type);
		names.sort(Reflect.compare);
		Sys.println(names + " " + Type.getInstanceFields(type));
		function call(name:String, args:Array<Dynamic>):Dynamic
			return Reflect.callMethod(null, Reflect.field(type, name), args);
		var value = call("_new", [10]);
		Sys.println([value, call("times", [value, 3]), call("get_twice", [value]), call("parse", ["7"])]);
		Sys.println(Reflect.field(type, "made") + " " + Meters.made);
		Reflect.setField(type, "made", 5);
		Sys.println(Meters.made);
	}
}
