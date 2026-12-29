class Main {
	static function main() {
		function walk(node) {
			node.next.value;
			walk((try null catch (e:Dynamic) node.next));
		}
		trace("unreachable");
	}
}
