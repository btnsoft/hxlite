package haxe;

import haxe.format.JsonParser;
import haxe.format.JsonPrinter;

class Json {
	public static inline function parse(text:String):Dynamic return JsonParser.parse(text);
	public static inline function stringify(value:Dynamic, ?replacer:(key:Dynamic, value:Dynamic) -> Dynamic, ?space:String):String
		return JsonPrinter.print(value, replacer, space);
}
