// The events of a compilation in their order. Two listeners are registered for each, and one adds a
// type, which starts another round of onAfterTyping. onAfterGenerate waits until main has ended.
class Main {
	static function main() {
		Events.install();
		Sys.println(haxe.Resource.getString("events"));
		Sys.println(Missing.made);
		sys.io.File.saveContent("state", "main has run");
	}
}
