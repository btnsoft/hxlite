class Main { static function two<T, A:Array<T>>(a:A, b:T):A return a;
 static function main() { two((null:Array<Null<Bool>>), "a"); } }
