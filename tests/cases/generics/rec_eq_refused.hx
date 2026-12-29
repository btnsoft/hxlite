class Main {
	static function isRoot(n) return n.parent == n;
	static function main() {
		var o:Dynamic = {};
		o.parent = o;
		trace(isRoot(o));
	}
}
