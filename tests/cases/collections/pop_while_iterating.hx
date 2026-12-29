class Main {
	static function main() {
		var a = [2, 9, 2, 4];
		for (x in a) a.pop();
		trace(a);
		a = [2, 9, 2, 4];
		Lambda.iter(a, x -> a.pop());
		trace(a);
	}
}
