class Main {
	static function main() {
		/* equal keys: the order of the rest shows the algorithm */
		var people = [for (i in 0...13) {age: i * 7 % 4, id: i}];
		people.sort((a, b) -> a.age - b.age);
		trace([for (p in people) p.age + ":" + p.id].join(" "));
		for (n in 0...9) {
			var seen = [];
			var l = [for (i in 0...n) i * 5 % 7];
			l.sort((a, b) -> {
				seen.push(a + "?" + b);
				a - b;
			});
			trace(l, seen.join(" "));
		}
		var merged = [for (i in 0...13) {age: i * 7 % 4, id: i}];
		haxe.ds.ArraySort.sort(merged, (a, b) -> a.age - b.age);
		trace([for (p in merged) p.age + ":" + p.id].join(" "));
	}
}
