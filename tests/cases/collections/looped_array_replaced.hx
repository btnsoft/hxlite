import haxe.ds.Vector;

class Main {
	static function main() {
		var a = [1, 2, 3];
		for (x in a) {
			if (x == 1)
				a = [7, 8, 9, 10];
			Sys.println(x);
		}
		var v = Vector.fromArrayCopy(["a", "b"]);
		for (s in v) {
			v = Vector.fromArrayCopy(["c", "d", "e"]);
			Sys.println(s);
		}
		/* a field is read once */
		var o = {list: [1, 2]};
		for (x in o.list) {
			o.list = [5, 6, 7];
			Sys.println(x);
		}
	}
}
