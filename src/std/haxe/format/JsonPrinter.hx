package haxe.format;

class JsonPrinter {
	static public function print(o:Dynamic, ?replacer:(key:Dynamic, value:Dynamic) -> Dynamic, ?space:String):String {
		var p = new JsonPrinter(replacer, space);
		p.write("", o);
		return p.buf.toString();
	}

	var buf:StringBuf;
	var replacer:(key:Dynamic, value:Dynamic) -> Dynamic;
	var indent:String;
	var pretty:Bool;
	var level = 0;

	function new(replacer:(key:Dynamic, value:Dynamic) -> Dynamic, space:String) {
		this.replacer = replacer;
		indent = space;
		pretty = space != null;
		buf = new StringBuf();
	}
	function line() if (pretty) {
		buf.add("\n");
		for (_ in 0...level) buf.add(indent);
	}
	function write(k:Dynamic, v:Dynamic) {
		if (replacer != null) v = replacer(k, v);
		switch Type.typeof(v) {
			case TUnknown: buf.add('"???"');
			case TObject: object(v);
			case TInt: buf.add(Std.string(v));
			case TFloat: buf.add(Math.isFinite(v) ? Std.string(v) : "null");
			case TFunction: buf.add('"<fun>"');
			case TClass(c):
				if (c == String) quote(v);
				else if (c == Array) {
					var a:Array<Dynamic> = v;
					buf.add("[");
					level++;
					for (i in 0...a.length) {
						if (i > 0) buf.add(",");
						line();
						write(i, a[i]);
					}
					level--;
					if (a.length > 0) line();
					buf.add("]");
				} else if (c == haxe.ds.StringMap) {
					var m:haxe.ds.StringMap<Dynamic> = v, o = {};
					for (k in m.keys()) Reflect.setField(o, k, m.get(k));
					object(o);
				} else if (c == Date) quote((v : Date).toString());
				else fields(v, Type.getInstanceFields(c));
			case TEnum(_): buf.add(Std.string(Type.enumIndex(v)));
			case TBool: buf.add(Std.string(v));
			case TNull: buf.add("null");
		}
	}
	function object(v:Dynamic) fields(v, Reflect.fields(v));
	function fields(v:Dynamic, names:Array<String>) {
		buf.add("{");
		var first = true;
		level++;
		for (f in names) {
			var x = Reflect.field(v, f);
			if (Reflect.isFunction(x)) continue;
			if (!first) buf.add(",");
			first = false;
			line();
			quote(f);
			buf.add(pretty ? ": " : ":");
			write(f, x);
		}
		level--;
		if (!first) line();
		buf.add("}");
	}
	function quote(s:String) {
		buf.add('"');
		for (i in 0...s.length) {
			var c:Int = StringTools.fastCodeAt(s, i);
			switch c {
				case '"'.code: buf.add('\\"');
				case "\\".code: buf.add("\\\\");
				case "\n".code: buf.add("\\n");
				case "\r".code: buf.add("\\r");
				case "\t".code: buf.add("\\t");
				case 8: buf.add("\\b");
				case 12: buf.add("\\f");
				case _: buf.addChar(c);
			}
		}
		buf.add('"');
	}
}
