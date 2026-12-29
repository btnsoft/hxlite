class Main {
	static function main() {
		trace(#if true "yes" #else "no" #end);
		trace(#if (true && !false) "yes" #else "no" #end);
		trace(#if ("") "yes" #else "no" #end);
		trace(#if (true == 1) "yes" #else "no" #end);
		trace(#if !true "yes" #else "no" #end);
	}
}
