package haxe;

class Serializer {
	public static var USE_CACHE = false;
	public static var USE_ENUM_INDEX = false;
	static var BASE64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789%:";

	var buf = new StringBuf();
	var cache:Array<Dynamic> = [];
	var shash = new haxe.ds.StringMap<Int>();
	var scount = 0;

	public var useCache:Bool;
	public var useEnumIndex:Bool;

	public function new() {
		useCache = USE_CACHE;
		useEnumIndex = USE_ENUM_INDEX;
	}

	public function toString() return buf.toString();
	public static function run(v:Dynamic) {
		var s = new Serializer();
		s.serialize(v);
		return s.toString();
	}

	function serializeString(s:String) {
		var known = shash.get(s);
		if (known != null) {
			buf.add("R" + known);
			return;
		}
		shash.set(s, scount++);
		var u = StringTools.urlEncode(s);
		buf.add("y" + u.length + ":" + u);
	}

	/* Emits a back reference when this very value was written before. */
	function serializeRef(v:Dynamic):Bool {
		for (i in 0...cache.length)
			if (cache[i] == v) {
				buf.add("r" + i);
				return true;
			}
		cache.push(v);
		return false;
	}

	function serializeFields(v:{}) {
		for (f in Reflect.fields(v)) {
			serializeString(f);
			serialize(Reflect.field(v, f));
		}
		buf.add("g");
	}

	function serializeArray(v:Array<Dynamic>) {
		buf.add("a");
		var gap = 0;
		function flush() {
			if (gap > 0) buf.add(gap == 1 ? "n" : "u" + gap);
			gap = 0;
		}
		for (x in v) {
			if (x == null) {
				gap++;
				continue;
			}
			flush();
			serialize(x);
		}
		flush();
		buf.add("h");
	}

	function serializeInstance(v:Dynamic, c:Class<Dynamic>) {
		if (useCache && serializeRef(v)) return;
		switch (cast c : Dynamic) {
			case _ == Array => true: serializeArray(v);
			case _ == haxe.ds.List => true:
				buf.add("l");
				var l:List<Dynamic> = v;
				for (x in l) serialize(x);
				buf.add("h");
			case _ == Date => true: buf.add("v" + (v : Date).getTime());
			case _ == haxe.ds.StringMap => true:
				buf.add("b");
				var m:haxe.ds.StringMap<Dynamic> = v;
				for (k in m.keys()) {
					serializeString(k);
					serialize(m.get(k));
				}
				buf.add("h");
			case _ == haxe.ds.IntMap => true:
				buf.add("q");
				var m:haxe.ds.IntMap<Dynamic> = v;
				for (k in m.keys()) {
					buf.add(":" + k);
					serialize(m.get(k));
				}
				buf.add("h");
			case _ == haxe.ds.ObjectMap => true:
				buf.add("M");
				var m:haxe.ds.ObjectMap<Dynamic, Dynamic> = v;
				for (k in m.keys()) {
					serialize(k);
					serialize(m.get(k));
				}
				buf.add("h");
			case _ == haxe.io.Bytes => true:
				var b:haxe.io.Bytes = v;
				buf.add("s" + Math.ceil(b.length * 8 / 6) + ":");
				buf.add(new haxe.crypto.BaseCode(haxe.io.Bytes.ofString(BASE64)).encodeBytes(b).toString());
			case _:
				if (useCache) cache.pop();
				if (Reflect.field(v, "hxSerialize") != null) {
					buf.add("C");
					serializeString(Type.getClassName(c));
					if (useCache) cache.push(v);
					v.hxSerialize(this);
					buf.add("g");
				} else {
					buf.add("c");
					serializeString(Type.getClassName(c));
					if (useCache) cache.push(v);
					serializeFields(v);
				}
		}
	}

	public function serialize(v:Dynamic) {
		switch Type.typeof(v) {
			case TNull: buf.add("n");
			case TInt: buf.add(v == 0 ? "z" : "i" + v);
			case TFloat:
				var f:Float = v;
				buf.add(Math.isNaN(f) ? "k" : !Math.isFinite(f) ? (f < 0 ? "m" : "p") : "d" + f);
			case TBool: buf.add(v ? "t" : "f");
			case TClass(c):
				if (c == String) serializeString(v); else serializeInstance(v, c);
			case TObject:
				if (Std.isOfType(v, Class)) {
					buf.add("A");
					serializeString(Type.getClassName(v));
				} else if (Std.isOfType(v, Enum)) {
					buf.add("B");
					serializeString(Type.getEnumName(v));
				} else {
					if (useCache && serializeRef(v)) return;
					buf.add("o");
					serializeFields(v);
				}
			case TEnum(e):
				if (useCache) {
					if (serializeRef(v)) return;
					cache.pop();
				}
				buf.add(useEnumIndex ? "j" : "w");
				serializeString(Type.getEnumName(e));
				if (useEnumIndex) buf.add(":" + Type.enumIndex(v)); else serializeString(Type.enumConstructor(v));
				buf.add(":");
				var ps = Type.enumParameters(v);
				buf.add(ps.length);
				for (p in ps) serialize(p);
				if (useCache) cache.push(v);
			case TFunction: throw "Cannot serialize function";
			case _: throw "Cannot serialize " + Std.string(v);
		}
	}

	public function serializeException(e:Dynamic) {
		buf.add("x");
		serialize(e);
	}
}
