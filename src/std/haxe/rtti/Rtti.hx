package haxe.rtti;

import haxe.rtti.CType;

/* Reads the description the compiler attached to a @:rtti class. */
class Rtti {
	public static function getRtti<T>(c:Class<T>):Classdef {
		var text:String = Reflect.field(c, "__rtti");
		if (text == null) throw 'Class ${Type.getClassName(c)} has no RTTI information, consider adding @:rtti';
		return switch new XmlParser().processElement(Xml.parse(text).firstElement()) {
			case TClassdecl(d): d;
			case t: throw 'Enum mismatch: expected TClassDecl but found $t';
		}
	}

	public static function hasRtti<T>(c:Class<T>):Bool return Type.getClassFields(c).indexOf("__rtti") >= 0;
}
