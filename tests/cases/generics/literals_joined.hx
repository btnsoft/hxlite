class B { public function new() {} }
class C extends B {}
class D extends B {}
class Main {
	static function main() {
		var a = [{y: new C()}, {y: new D()}];
		var n = [{y: 1}, {y: 2.5}], q = true ? {y: 1} : {y: 1.5};
		var s = switch (n.length) { case 1: {y: 1}; case _: {y: 2.5}; };
		var k = {y: 1}, l = {y: 1.5}, both = [k, l];
		trace(a.length, n, q, s, both);
	}
}
