package haxe;

typedef TypeResolver = {
	function resolveClass(name:String):Class<Dynamic>;
	function resolveEnum(name:String):Enum<Dynamic>;
}

private class DefaultResolver {
	public function new() {}
	public function resolveClass(name:String):Class<Dynamic> return Type.resolveClass(name);
	public function resolveEnum(name:String):Enum<Dynamic> return Type.resolveEnum(name);
}

private class NullResolver {
	public function new() {}
	public function resolveClass(name:String):Class<Dynamic> return null;
	public function resolveEnum(name:String):Enum<Dynamic> return null;
}

class Unserializer {
	public static var DEFAULT_RESOLVER:TypeResolver = new DefaultResolver();
	static var BASE64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789%:";

	var buf:String;
	var pos = 0;
	var length:Int;
	var cache:Array<Dynamic> = [];
	var scache:Array<String> = [];
	var resolver:TypeResolver;

	public function new(buf:String) {
		this.buf = buf;
		length = buf.length;
		if (DEFAULT_RESOLVER == null) DEFAULT_RESOLVER = new DefaultResolver();
		resolver = DEFAULT_RESOLVER;
	}

	public function setResolver(r) resolver = r == null ? new NullResolver() : r;
	public function getResolver() return resolver;
	public static function run(v:String):Dynamic return new Unserializer(v).unserialize();

	inline function get(p:Int):Int return StringTools.fastCodeAt(buf, p);
	inline function peek():Int return get(pos);
	inline function take():Int return get(pos++);

	function readDigits():Int {
		var neg = false, v = 0, from = pos;
		while (true) {
			var c = peek();
			if (c == "-".code && pos == from) neg = true;
			else if (c >= "0".code && c <= "9".code) v = v * 10 + (c - "0".code);
			else break;
			pos++;
		}
		return neg ? -v : v;
	}

	function readFloat():Float {
		var from = pos;
		while (pos < length) {
			var c = peek();
			if ((c >= "0".code && c <= "9".code) || c == "+".code || c == "-".code || c == ".".code || c == "e".code || c == "E".code) pos++; else break;
		}
		return Std.parseFloat(buf.substring(from, pos));
	}

	/* "<count>:" followed by that many characters */
	function readBlock(what:String):String {
		var n = readDigits();
		if (take() != ":".code || length - pos < n) throw 'Invalid $what length';
		pos += n;
		return buf.substr(pos - n, n);
	}

	function unserializeObject(o:{}) {
		while (true) {
			if (pos >= length) throw "Invalid object";
			if (peek() == "g".code) break;
			var k:Dynamic = unserialize();
			if (!Std.isOfType(k, String)) throw "Invalid object key";
			Reflect.setField(o, k, unserialize());
		}
		pos++;
	}

	function unserializeEnum<T>(e:Enum<T>, name:String):T {
		if (take() != ":".code) throw "Invalid enum format";
		var count = readDigits();
		if (count == 0) return Type.createEnum(e, name);
		return Type.createEnum(e, name, [for (_ in 0...count) unserialize()]);
	}

	function findClass(name:String):Class<Dynamic> {
		var c = resolver.resolveClass(name);
		if (c == null) throw "Class not found " + name;
		return c;
	}
	function findEnum(name:String):Enum<Dynamic> {
		var e = resolver.resolveEnum(name);
		if (e == null) throw "Enum not found " + name;
		return e;
	}
	function keep<T>(v:T):T {
		cache.push(v);
		return v;
	}
	function closed() {
		if (peek() != "h".code) return false;
		pos++;
		return true;
	}

	public function unserialize():Dynamic {
		var at = pos;
		switch take() {
			case "n".code: return null;
			case "t".code: return true;
			case "f".code: return false;
			case "z".code: return 0;
			case "i".code: return readDigits();
			case "d".code: return readFloat();
			case "k".code: return Math.NaN;
			case "m".code: return Math.NEGATIVE_INFINITY;
			case "p".code: return Math.POSITIVE_INFINITY;
			case "y".code:
				var s = StringTools.urlDecode(readBlock("string"));
				scache.push(s);
				return s;
			case "R".code:
				var n = readDigits();
				if (n < 0 || n >= scache.length) throw "Invalid string reference";
				return scache[n];
			case "r".code:
				var n = readDigits();
				if (n < 0 || n >= cache.length) throw "Invalid reference";
				return cache[n];
			case "x".code: throw unserialize();
			case "a".code:
				var a:Array<Dynamic> = keep([]);
				while (!closed()) {
					if (peek() == "u".code) {
						pos++;
						var n = readDigits();
						a[a.length + n - 1] = null;
					} else a.push(unserialize());
				}
				return a;
			case "o".code:
				var o = keep({});
				unserializeObject(o);
				return o;
			case "c".code:
				var o = keep(Type.createEmptyInstance(findClass(unserialize())));
				unserializeObject(o);
				return o;
			case "C".code:
				var o:Dynamic = keep(Type.createEmptyInstance(findClass(unserialize())));
				o.hxUnserialize(this);
				if (take() != "g".code) throw "Invalid custom data";
				return o;
			case "w".code:
				var e = findEnum(unserialize());
				return keep(unserializeEnum(e, unserialize()));
			case "j".code:
				var name:String = unserialize(), e = findEnum(name);
				pos++;
				var i = readDigits(), tag = Type.getEnumConstructs(e)[i];
				if (tag == null) throw "Unknown enum index " + name + "@" + i;
				return keep(unserializeEnum(e, tag));
			case "l".code:
				var l = keep(new List<Dynamic>());
				while (!closed()) l.add(unserialize());
				return l;
			case "b".code:
				var m = keep(new haxe.ds.StringMap<Dynamic>());
				while (!closed()) {
					var k:String = unserialize();
					m.set(k, unserialize());
				}
				return m;
			case "q".code:
				var m = keep(new haxe.ds.IntMap<Dynamic>()), c = take();
				while (c == ":".code) {
					var k = readDigits();
					m.set(k, unserialize());
					c = take();
				}
				if (c != "h".code) throw "Invalid IntMap format";
				return m;
			case "M".code:
				var m = keep(new haxe.ds.ObjectMap<{}, Dynamic>());
				while (!closed()) {
					var k:Dynamic = unserialize();
					m.set(k, unserialize());
				}
				return m;
			case "v".code:
				if (StringTools.fastCodeAt(buf, pos + 4) == "-".code) {
					pos += 19;
					return keep(Date.fromString(buf.substr(pos - 19, 19)));
				}
				return keep(Date.fromTime(readFloat()));
			case "s".code:
				var s = readBlock("bytes");
				return keep(new haxe.crypto.BaseCode(haxe.io.Bytes.ofString(BASE64)).decodeBytes(haxe.io.Bytes.ofString(s)));
			case "A".code: return findClass(unserialize());
			case "B".code: return findEnum(unserialize());
			case _:
		}
		pos = at;
		throw "Invalid char " + buf.charAt(pos) + " at position " + pos;
	}
}
