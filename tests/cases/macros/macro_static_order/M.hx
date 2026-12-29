class M {
	static var n = 0;
	static var a = ++n;
	static var b = ++n;
	static var list:Array<String> = [];
	static var one = add("one");
	static var two = add("two");
	static var late = 1;
	static var from = S.inc();
	static function __init__() late = 5;
	static function add(s:String) { list.push(s); return s; }
	macro public static function count() return macro $v{n};
	macro public static function names() return macro $v{list.concat([Std.string(late)])};
	macro public static function made() {
		var p:P = Type.createInstance(Type.resolveClass("P"), []);
		return macro $v{p.hi() + Reflect.field(P, "q") + Type.getClassFields(P).length};
	}
	macro public static function other() return macro $v{S.n + from};
}
