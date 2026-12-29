@:genericBuild(M.build()) class T<X:Bool> {}
typedef Z = T<String>;
class Main { static function main() { var a:T<String> = 1; trace(a); } }
