class A { public function new() {} }
class B extends A {}
class P {
	public function new() {}
	overload public extern inline function add(p:A) return "A";
	overload public extern inline function add(p:Main) return "Main";
	overload public extern inline function add(x:Float = 0, y:Float = 0) return "numbers";
	overload public extern inline function put(v:Dynamic) return "Dynamic";
	overload public extern inline function put(v:String) return "String";
	overload public extern inline function sub(v:B) return "B";
	overload public extern inline function sub(v:A) return "A";
}
abstract Shown(P) from P {
	public inline function add(p) return this.add(p);
	public inline function put(v) return this.put(v);
	public inline function sub(v) return this.sub(v);
}
class Main {
	static function late(p:P, v) return p.sub(v);
	static function main() {
		var s:Shown = new P(), x = null;
		Sys.println(s.add(new A()) + " " + s.put("s") + " " + s.sub(new B()));
		Sys.println(late(new P(), new B()) + " " + new P().sub(x));
	}
}
