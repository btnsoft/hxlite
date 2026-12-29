class C { public function new() {} public extern inline function m() return 1; public inline function k() return 2; public function z() return 3; extern public static inline function s() return 4; }
class D extends C { }
class E { public extern inline function new() {} }
class Main { static function main() {
	var c:Dynamic = new C(); trace(new C().m(), c.m, Reflect.hasField(c, "m"), Type.getInstanceFields(C), Type.getClassFields(C), c.k != null, new D().m());
	trace(Type.getInstanceFields(D)); 
	try c.m() catch (e:Dynamic) trace(e);
} }
