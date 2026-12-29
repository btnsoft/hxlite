package haxe.rtti;

class Meta {
	static function meta(t:Dynamic, part:String):Dynamic {
		var m = NativeMeta.of(t);
		var r = m == null ? null : Reflect.field(m, part);
		return r == null ? {} : r;
	}
	public static function getType(t:Dynamic):Dynamic<Array<Dynamic>> return meta(t, "obj");
	public static function getStatics(t:Dynamic):Dynamic<Dynamic<Array<Dynamic>>> return meta(t, "statics");
	public static function getFields(t:Dynamic):Dynamic<Dynamic<Array<Dynamic>>> return meta(t, "fields");
}

private class NativeMeta {
	public static function of(t:Dynamic):Dynamic;
}
