class Link {
	public var next:Link;
	public var value:Int;
	public function new(value:Int, ?next:Link) {
		this.value = value;
		this.next = next;
	}
}
class Main {
	static function main() {
		function sum(node, count:Int):Int {
			if (count == 0) return 0;
			var n:Int = node.next.value;
			return n + sum((try node.next catch (e:Dynamic) null), count - 1);
		}
		var first = new Link(0, new Link(2, new Link(5)));
		trace(sum(first, 2));
	}
}
