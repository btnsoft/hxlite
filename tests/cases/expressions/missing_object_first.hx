class P { public var x:Int; public var l:Array<Int>; public function new() {} public function f(a:Int):P return this; public dynamic function d(a:Int) {} }
class Main {
	static function id<T>(n:T):T { trace(n); return n; }
	static function none():P { trace("none"); return null; }
	static function t(f:Void->Void) try f() catch (e:Dynamic) trace(e);
	static function main() {
		var p:P = null, a:Array<Int> = null, s:String = null, y:Dynamic = null, q = new P();
		t(() -> p.f(id(1)));
		t(() -> none().f(id(2)));
		t(() -> p.d(id(3)));
		t(() -> p.x = id(4));
		t(() -> none().x = id(5));
		t(() -> a[id(6)] = id(7));
		t(() -> trace(a[id(8)]));
		t(() -> a.push(id(9)));
		t(() -> s.charAt(id(10)));
		t(() -> y.foo(id(11)));
		t(() -> q.l[id(12)] = 1);
		t(() -> q.f(id(13)).f(id(14)));
		t(() -> none().x = q.x > 0 ? id(15) : id(16));
	}
}
