class Main {
	static function where(?p:haxe.PosInfos) return p.lineNumber;
	static function main() {
		Sys.println(where());
#line 500
		Sys.println(where());

		Sys.println(where());
#if missing
#line 900
#end
#line 0x10 /* the rest of this line keeps its number */ Sys.println(where());
		Sys.println(where());
#line 3
		try throw new haxe.Exception("x") catch (e)
			Sys.println(e.stack.toString());
	}
}
