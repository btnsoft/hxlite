package haxe;

class Log {
	public static function formatOutput(v:Dynamic, infos:PosInfos):String {
		var str = Std.string(v);
		if (infos == null) return str;
		if (infos.customParams != null)
			for (p in infos.customParams) str += ", " + Std.string(p);
		return infos.fileName + ":" + infos.lineNumber + ": " + str;
	}
	public static dynamic function trace(v:Dynamic, ?infos:PosInfos):Void {
		if (infos == null || infos.customParams == null) Sys.println(formatOutput(v, infos));
		else Sys.println(infos.fileName + ":" + infos.lineNumber + ": " + [v].concat(infos.customParams).map(Std.string).join(","));
	}
	@:noCompletion public static dynamic function clear():Void {}
}
