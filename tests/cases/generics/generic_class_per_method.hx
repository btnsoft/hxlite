class Main {
	static function main() {
		Tools.same("a");
		Tools.same([1]);
		for (n in ["Tools_same_String", "Tools_same_Array_Int", "Tools_same"]) {
			var c = Type.resolveClass(n);
			Sys.println(n + " " + (c == null ? null : Type.getClassFields(c)));
		}
		Sys.println(Tools.calls);
	}
}
@:genericClassPerMethod
class Tools {
	public static var calls = 0;
	@:generic public static function same<T>(a:T):T {
		calls++;
		return a;
	}
}
