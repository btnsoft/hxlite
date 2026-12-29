using Main.Tests;

class Tests {
	public static inline function isEmpty(s:Null<String>):Bool
		return s == null || s.length == 0;

	public static inline function has(s:Null<String>):Bool
		return s != null;

	public static inline function nested(s:Null<String>):Bool {
		return isEmpty(s);
	}

	public static inline function named(o:Item):Bool
		return o.name != null;
}

class Item {
	public var name:Null<String>;

	public function new(?name:String)
		this.name = name;

	public inline function known():Bool
		return name != null;

	@:nullSafety(Strict)
	public function size():Int
		return known() ? name.length : -1;
}

/* What an inline function finds out about null holds for the caller. */
@:nullSafety(Strict)
class Main {
	static function early(a:String, b:Null<String>):Int {
		if (a.isEmpty() || b.isEmpty())
			return 0;
		return b.length;
	}

	static function negated(s:Null<String>):Int {
		if (!s.nested())
			return s.length;
		return 0;
	}

	static function assigned(s:Null<String>):Int {
		if (!s.has())
			s = "new";
		return s.length;
	}

	static function field(o:Item):Int
		return o.name.has() ? o.name.length : -1;

	static function owner(o:Item):Int
		return Tests.named(o) && o.name.length > 0 ? o.name.length : -1;

	static function object(o:Item):Int
		return o.known() ? o.name.length : -1;

	static function main() {
		Sys.println([early("a", "bcd"), early("a", null), negated("ab"), negated(null), assigned(null), assigned("x")]);
		Sys.println([for (o in [new Item("four"), new Item()]) [field(o), owner(o), object(o), o.size()]]);
	}
}
