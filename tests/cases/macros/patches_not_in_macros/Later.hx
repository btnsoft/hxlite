/* The program sees this class with the changes of Hub.use(), macros see it as it is here. */
class Later {
	public var y:Int;

	static var gone = 3;

	public function new() {}

	public static function show():String
		return haxe.rtti.Meta.getType(Later) + " " + Reflect.hasField(Later, "gone") + " " + new Later().y;
}
