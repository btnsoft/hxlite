/* While a group is matched again, a reference to it still means what it held before. */
class Main { static function main() {
 trace(~/(a|b\1)+c/.match("abac")); var r = ~/(a|b\1)+c/; r.match("abac"); trace(r.matched(0), r.matched(1));
 trace(~/([\da]|c*\1){2}?c\1*|\w/g.replace("1cx", "<$&>")); trace(~/(?:(x)|b\1)+/.replace("xbxbxx", "-"));
} }
