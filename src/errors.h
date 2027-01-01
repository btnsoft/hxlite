/* The codes of errors and warnings, and the messages that more than one place gives.
 *
 * A message with a single place stands there, where the code around it explains it. One that is
 * needed a second time moves here.
 *
 * Tests, editors and macros rely on the codes, so a code keeps its text. */
#ifndef HXL_ERRORS_H
#define HXL_ERRORS_H

/* ---- codes of errors ---- */

#define ERR_ABSTRACT_ACCESS     "ABSTRACT_ACCESS"
#define ERR_ABSTRACT_FIELD      "ABSTRACT_FIELD"
#define ERR_ABSTRACT_OPERATOR   "ABSTRACT_OPERATOR"
#define ERR_ABSTRACT_TYPE       "ABSTRACT_TYPE"
#define ERR_ASSIGN_FINAL        "ASSIGN_FINAL"
#define ERR_ASSIGN_TARGET       "ASSIGN_TARGET"
#define ERR_BAD_DIRECTIVE       "BAD_DIRECTIVE"
#define ERR_CALL_ARITY          "CALL_ARITY"
#define ERR_CONSTRAINT          "CONSTRAINT"
#define ERR_CONSTRUCTOR         "CONSTRUCTOR"
#define ERR_DUPLICATE_FIELD     "DUPLICATE_FIELD"
#define ERR_DUPLICATE_NAME      "DUPLICATE_NAME"
#define ERR_EXIT                "EXIT"
#define ERR_EXTRA_FIELD         "EXTRA_FIELD"
#define ERR_FIELD_NOT_FOUND     "FIELD_NOT_FOUND"
#define ERR_GENERIC             "GENERIC"
#define ERR_HOST_SIGNATURE      "HOST_SIGNATURE"
#define ERR_INFERENCE           "INFERENCE"
#define ERR_INLINE              "INLINE"
#define ERR_INTERNAL            "INTERNAL"
#define ERR_INVALID_ACCESS      "INVALID_ACCESS"
#define ERR_INVALID_DECLARATION "INVALID_DECLARATION"
#define ERR_INVALID_MODIFIER    "INVALID_MODIFIER"
#define ERR_INVALID_VALUE       "INVALID_VALUE"
#define ERR_INVALID_WARNING     "INVALID_WARNING"
#define ERR_LEX_CHAR            "LEX_CHAR"
#define ERR_LEX_COMMENT         "LEX_COMMENT"
#define ERR_LEX_ESCAPE          "LEX_ESCAPE"
#define ERR_LEX_MARKUP          "LEX_MARKUP"
#define ERR_LEX_NUMBER          "LEX_NUMBER"
#define ERR_LEX_REGEX           "LEX_REGEX"
#define ERR_LEX_STRING          "LEX_STRING"
#define ERR_LIMIT               "LIMIT"
#define ERR_LOOP_CONTROL        "LOOP_CONTROL"
#define ERR_MACRO_CONTEXT       "MACRO_CONTEXT"
#define ERR_MATCH_INCOMPLETE    "MATCH_INCOMPLETE"
#define ERR_METADATA            "METADATA"
#define ERR_MISSING_FIELD       "MISSING_FIELD"
#define ERR_MISSING_RETURN      "MISSING_RETURN"
#define ERR_NAME_UNKNOWN        "NAME_UNKNOWN"
#define ERR_NOT_CALLABLE        "NOT_CALLABLE"
#define ERR_NOT_INDEXABLE       "NOT_INDEXABLE"
#define ERR_NOT_ITERABLE        "NOT_ITERABLE"
#define ERR_NULL_SAFETY         "NULL_SAFETY"
#define ERR_OPERATOR_TYPE       "OPERATOR_TYPE"
#define ERR_OVERLOAD            "OVERLOAD"
#define ERR_OVERRIDE            "OVERRIDE"
#define ERR_PACKAGE             "PACKAGE"
#define ERR_PARSE_EXPECTED      "PARSE_EXPECTED"
#define ERR_PARSE_EXPR          "PARSE_EXPR"
#define ERR_PARSE_IDENTIFIER    "PARSE_IDENTIFIER"
#define ERR_PARSE_SEMICOLON     "PARSE_SEMICOLON"
#define ERR_PARSE_UNEXPECTED    "PARSE_UNEXPECTED"
#define ERR_PATTERN             "PATTERN"
#define ERR_PRIVATE_ACCESS      "PRIVATE_ACCESS"
#define ERR_READ_ONLY           "READ_ONLY"
#define ERR_RECURSIVE_CAST      "RECURSIVE_CAST"
#define ERR_RECURSIVE_TYPE      "RECURSIVE_TYPE"
#define ERR_RETURN_OUTSIDE      "RETURN_OUTSIDE"
#define ERR_STATIC_INIT         "STATIC_INIT"
#define ERR_THROW               "THROW"
#define ERR_TYPE_MISMATCH       "TYPE_MISMATCH"
#define ERR_TYPE_NOT_FOUND      "TYPE_NOT_FOUND"
#define ERR_TYPE_PARAMS         "TYPE_PARAMS"
#define ERR_UNINITIALIZED       "UNINITIALIZED"
#define ERR_UNSUPPORTED         "UNSUPPORTED"
/* An error of the call and not of the program: a macro gets it as a plain exception. The second
 * form has the code it is reported with when nobody catches it. */
#define ERR_THROW_AS(code) ERR_THROW ":" code

/* ---- kinds of warnings ---- the names of Haxe, see WARNING_GROUPS in warn.c */

#define WARN_CONSTRUCTOR_INLINING_CANCELLED "WConstructorInliningCancelled"
#define WARN_DEPRECATED                     "WDeprecated"
#define WARN_DEPRECATED_ENUM_ABSTRACT       "WDeprecatedEnumAbstract"
#define WARN_EXTERN_WITH_EXPR               "WExternWithExpr"
#define WARN_INFO                           "WInfo"
#define WARN_TYPER                          "WTyper"
#define WARN_UNSAFE_ENUM_EQUALITY           "WUnsafeEnumEquality"
#define WARN_UNUSED_PATTERN                 "WUnusedPattern"
#define WARN_VAR_INIT                       "WVarInit"
#define WARN_VAR_SHADOW                     "WVarShadow"

/* ---- messages: names and access ---- */

#define MSG_NULL_ACCESS               "Null Access"
#define MSG_FIELD_ACCESS_ON_NULL      "field access on null"
#define MSG_TYPE_NOT_FOUND            "Type not found : %s"
#define MSG_TYPE_NOT_FOUND_PREFIX     "Type not found :"
#define MSG_MODULE_LACKS_TYPE         "Module %s does not define type %s"
#define MSG_UNKNOWN_IDENTIFIER        "Unknown identifier : %s"
#define MSG_IDENTIFIER_EXPECTED       "Identifier expected"
#define MSG_NO_FIELD                  "%s has no field %s"
#define MSG_NOT_A_VALUE               "%s is not a value"
#define MSG_PRIVATE_TYPE              "Cannot access private type %s in module %s"
#define MSG_PRIVATE_CONSTRUCTOR       "Cannot access private constructor of %s"
#define MSG_PRIVATE_IMPORT            "Importing private declarations from a module is not allowed"
#define MSG_NOT_READABLE              "This expression cannot be accessed for reading"
#define MSG_NOT_WRITABLE              "This expression cannot be accessed for writing"
#define MSG_INVALID_ASSIGN            "Invalid assign"
#define MSG_ASSIGN_TO_FINAL           "Cannot assign to final"
#define MSG_FINAL_ABSTRACT_VALUE      "Cannot modify abstract value of final field"
#define MSG_ABSTRACT_FIELD_NOT_STATIC "Cannot access non-static abstract field statically"
#define MSG_SUPER_AS_VALUE            "Cannot use super as value"
#define MSG_SUPER_DYNAMIC_METHOD      "Cannot call super.%s since it's a dynamic method"

/* ---- messages: expressions and calls ---- */

#define MSG_INVALID_EXPRESSION         "Invalid expression"
#define MSG_INVALID_OPERATION          "Invalid operation"
#define MSG_EXPRESSION_NOT_ALLOWED     "Expression not allowed here"
#define MSG_EXPRESSION_AS_VALUE        "Cannot use this expression as value"
#define MSG_VOID_AS_VALUE              "Cannot use Void as value"
#define MSG_VOID_VARIABLE              "Variables of type Void are not allowed"
#define MSG_STRING_EXPECTED            "String expected"
#define MSG_TOO_MANY_ARGUMENTS         "Too many arguments"
#define MSG_NOT_ENOUGH_ARGUMENTS       "Not enough arguments"
#define MSG_NO_CONSTRUCTOR             "%s does not have a constructor"
#define MSG_CANNOT_CONSTRUCT           "Cannot construct %s"
#define MSG_NOT_CONSTRUCTIBLE          "%s cannot be constructed"
#define MSG_ABSTRACT_NOT_CONSTRUCTIBLE "%s is abstract and cannot be constructed"
#define MSG_DYNAMIC_ITERATION \
    "You can't iterate on a Dynamic value, please specify Iterator or Iterable"
#define MSG_NULLABLE_CONDITION         "Cannot use nullable value as condition in \"if\"."
#define MSG_NULLABLE_ACCESS            "Cannot access \"%s\" of a nullable value."

/* ---- messages: inlining ---- */

#define MSG_INLINE_SUPER              "Cannot inline function containing super"
#define MSG_INLINE_RETURN             "Cannot inline a not final return"
#define MSG_INLINE_FORCED_CONSTRUCTOR "Forced inline constructor could not be inlined"
#define MSG_INLINE_EXTERN_CONSTRUCTOR "Extern constructor could not be inlined"
#define MSG_INLINE_STATIC_LOCAL       "Inline functions cannot have static locals"
#define MSG_INLINE_NOT_CONSTANT       "Inline variable initialization must be a constant value"

/* ---- messages: patterns ---- */

#define MSG_PATTERN_TYPE        "Incompatible pattern"
#define MSG_PATTERN_UNKNOWN     "Unrecognized pattern: %s"
#define MSG_PATTERNS_UNMATCHED  "Unmatched patterns: %s"
#define MSG_PATTERN_BOUND_TWICE "Variable %s is bound multiple times"
#define MSG_PATTERN_NOT_BOUND   "Variable %s must appear exactly once in each sub-pattern"

/* ---- messages: types ---- */

#define MSG_TYPE_SHOULD_BE         "%s should be %s"
#define MSG_TYPE_REDEFINED         "Type name %s is redefined from module %s"
#define MSG_NAME_REDEFINED \
    "Name %s is already defined in this module\nPrevious declaration here"
#define MSG_TYPE_NAME_LOWERCASE    "Type name should start with an uppercase letter"
#define MSG_INVALID_NAME           "\"%s\" is not a valid %s name."
#define MSG_RECURSIVE_CLASS        "Recursive class"
#define MSG_RECURSIVE_TYPEDEF      "Recursive typedef is not allowed"
#define MSG_SIGNATURE_LOOP \
    "Loop found in cascading signatures definitions. Please change order/import"
#define MSG_EXTENDS_NO_STRUCTURE   "Can only extend structures"
#define MSG_TOO_FEW_TYPE_PARAMS    "Not enough type parameters for %s"
#define MSG_TYPE_PARAM_UNKNOWN     "Could not determine type for parameter %s"
#define MSG_TYPE_PARAM_DEFAULT     "Default type parameters are only supported on types"
#define MSG_GENERIC_WITHOUT_PARAMS "Generic functions must have type parameters"
#define MSG_GENERIC_CONST_VALUE \
    "Only @:const type parameters on @:generic classes can be used as value"
#define MSG_NO_ABSTRACT_TO         "Abstract %s has no @:to function that accepts %s"
#define MSG_ABSTRACT_FROM_STATIC   "@:from cast functions must be static"
#define MSG_ABSTRACT_RESOLVE_TYPE  "Field type of resolve must be %s -> String -> T"
#define MSG_HOST_SIGNATURE         "%s is declared as %s, the host provides %s"
#define MSG_NESTED_TOO_DEEP        "Too many nested declarations"

/* ---- messages: fields ---- */

#define MSG_FIELD_TYPE_REQUIRED     "Explicit type required for field %s"
#define MSG_EXTERN_TYPE_REQUIRED    "Type required for extern classes and interfaces"
#define MSG_FIELD_TYPE_CHANGED      "Cannot redefine field %s with different type"
#define MSG_FIELD_STATIC_AND_MEMBER \
    "Same field name can't be used for both static and instance : %s"
#define MSG_FIELD_OF_ABSTRACT       "Cannot declare member variable in abstract"
#define MSG_FIELD_VOID              "Fields of type Void are not allowed"
#define MSG_STRUCTURE_FIELD_VOID    "Fields of type Void are not allowed in structures"
#define MSG_INTERFACE_CONSTRUCTOR   "An interface cannot have a constructor"
#define MSG_INTERFACE_BODY          "An interface method cannot have a body"
#define MSG_CONSTRUCTOR_RETURN_TYPE "A class constructor can't have a return type"
#define MSG_MODIFIER_CONFLICT       "Conflicting access modifier %s\nConflicts with this"
#define MSG_OVERRIDE_WITHOUT_PARENT \
    "Invalid modifier: override on field of class that has no parent"
#define MSG_MACRO_ARRAY_ACCESS      "Invalid modifier: macro on array-access function"
#define MSG_REST_OPTIONAL           "Rest argument cannot be optional"
#define MSG_REST_DEFAULT            "Rest argument cannot have default value"
#define MSG_REST_NOT_LAST           "Rest should only be used for the last function argument"

/* ---- messages: syntax ---- */

#define MSG_UNEXPECTED           "Unexpected %s"
#define MSG_UNEXPECTED_BRACE     "Unexpected }"
#define MSG_EXPECTED_EXPRESSION  "Expected expression"
#define MSG_UNTERMINATED_STRING  "Unterminated string"
#define MSG_UNCLOSED_CONDITIONAL "Unclosed conditional compilation block"
#define MSG_INVALID_HEX_INTEGER  "Invalid hexadecimal integer"
#define MSG_INTEGER_SUFFIX       "%s is not a valid integer suffix"
#define MSG_FLOAT_SUFFIX         "%s is not a valid float suffix"
#define MSG_REGEX_NO_SUBPATTERN  "reference to non-existent subpattern"
#define MSG_REGEX_CLASS_RANGE    "invalid range in character class"
#define MSG_REGEX_QUANTIFIER     "quantifier does not follow a repeatable item"

/* ---- messages: macros ---- */

#define MSG_MACRO_CALL         "Invalid macro call"
#define MSG_MACRO_PATH         "Invalid macro path"
#define MSG_MACRO_BUILD_PARAMS "Invalid build parameters"
#define MSG_MACRO_TOO_DEEP     "Too many nested macro calls"
#define MSG_MACRO_NOT_RUNNING  "The compiler can only be asked while a macro runs"

/* ---- messages: running programs ---- */

#define MSG_STACK_OVERFLOW                 "Stack overflow"
#define MSG_STEP_LIMIT                     "Step limit reached"
#define MSG_CANNOT_CALL                    "Cannot call %s"
#define MSG_TOO_MANY_CONSTRUCTOR_ARGUMENTS "Too many constructor arguments"
#define MSG_INVALID_POSITION               "Invalid position"
#define MSG_INVALID_RANGE                  "Invalid range"
#define MSG_INVALID_LENGTH                 "Invalid length"
#define MSG_INVALID_DATE                   "Invalid date"
#define MSG_DATE_TOO_LARGE                 "Result too large(mktime, )"
#define MSG_BAD_FILE                       "Bad file descriptor"
#define MSG_LONE_COMPARISON                "comparison without a jump"

/* ---- messages: calls of the host ---- */

#define MSG_NO_RESULT_PLACE     "No place for the result"
#define MSG_NO_VALUE            "No value was given"
#define MSG_NO_ARGUMENTS        "Arguments are missing"
#define MSG_NO_PROGRAM          "No compiled program"
#define MSG_PROGRAM_RUNNING     "The program cannot be replaced while it runs"
#define MSG_PROGRAM_COMPILING   "Another program is being compiled"
#define MSG_ARGUMENT_COUNT      "Wrong number of arguments: %d expected, %zu given"
#define MSG_TOO_MANY_PARAMETERS \
    "Functions with more than %d parameters cannot be called from outside"
#define MSG_FUNCTION_NAME       "Functions are called by a name such as \"Main.tick\""
#define MSG_UNKNOWN_FUNCTION    "Unknown function %.200s"
#define MSG_STALE_REFERENCE     "The reference has ended or belongs to another VM"
#define MSG_INDEX_OUTSIDE       "Index %zu is outside of the array of length %d"
#define MSG_NOT_ENUM_VALUE      "The value is not an enum value"
#define MSG_VALUE_IS_NOT        "The value is not %s"
#define MSG_TYPE_NOT_USED       "The program does not use %s"
#define MSG_RELOAD_MISSING      "the new program has no %.100s"
#define MSG_RELOAD_CHANGED      "%.100s.%.80s has changed"

#endif
