enum E {
	A;
	B(i:Int);
	C(s:String, e:E);
}

class Main {
	static function main() {
		var all:Array<Dynamic> = [A, B(1), B(2), C("a", A), [1], {x: 1}, null, true, 1, "s", Main];
		for (a in all) trace([for (b in all) Reflect.compare(a, b)].join(" "), [for (b in all) a < b].join(" "), [for (b in all) a >= b].join(" "));
		var l = [C("z", A), B(3), A, B(1), A, C("a", B(2))];
		l.sort(Reflect.compare);
		trace(l);
	}
}
