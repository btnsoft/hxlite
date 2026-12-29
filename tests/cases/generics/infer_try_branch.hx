class Main {
	static function main() {
		function fromCatch(node) {
			node.next.value;
			fromCatch((try node.next catch (e:Dynamic) null));
		}
		function fromElse(node) {
			node.next.value;
			fromElse(true ? node.next : null);
		}
		trace("ok");
	}
}
