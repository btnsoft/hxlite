class P { public var x = 1; public function new() {} public function f() return x; }
class Main {
	static function t(f:Void->Dynamic) try trace(f()) catch (e:Dynamic) trace(e);
	static function main() {
		var d:Dynamic = 5, p:P = d, s:String = d, a:Array<Int> = d, k:Dynamic = "x", l = [1, 2];
		t(() -> p.x);
		t(() -> p.x = 1);
		t(() -> p.f());
		t(() -> s.length);
		t(() -> s.toUpperCase());
		t(() -> a.length);
		t(() -> a.push(1));
		t(() -> l[k]);
		t(() -> l[k] = 1);
		d = {x: 4};
		p = d;
		t(() -> p.x);
		t(() -> d[k]);
	}
}
