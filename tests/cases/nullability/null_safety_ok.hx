class Node {
	public var next:Null<Node>;
	public var label:Null<String>;
	public function new(?label:String, ?next:Node) { this.label = label; this.next = next; }
}
@:nullSafety(Strict)
class Main {
	var title:String;
	var size:Int = 0;
	function new(?t:String) { if (t == null) title = "none"; else title = t; size = title.length; }
	static function chain(n:Null<Node>):String {
		var out = "";
		while (n != null) {
			final l = n.label;
			out += l == null ? "?" : l.toUpperCase();
			n = n.next;
		}
		return out;
	}
	static function early(?s:String, ?k:String):Int {
		if (s == null || k == null) return -1;
		return s.length * k.length;
	}
	static function pick(s:Null<String>):String
		return switch (s) { case null: "nil"; case "a": "first"; case v: v + v.length; };
	static function twice(f:()->Int):Int return f() + f();
	static function main() {
		trace(chain(new Node("a", new Node(null, new Node("c")))), chain(null));
		trace(early("abc", "de"), early("abc"), early());
		trace(pick(null), pick("a"), pick("zz"));
		var s:Null<String> = Std.random(1) == 0 ? "word" : null;
		if (s != null) trace(twice(() -> s.length), [1, 2].map(i -> i * s.length));
		var t = s ?? "other";
		trace(t.length, new Main().title, new Main("x").size);
		@:nullSafety(Off) var free:String = null;
		trace(free);
	}
}
