// Из модуля Маришкин.
#pragma once

#include "vfy/lexer/token.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace vfy::ast {

using SymbolId = std::uint64_t;

enum class TypeKind { Int, Rat, Poly };

struct Type {
    TypeKind kind{TypeKind::Int};
    // Used only for poly[N]. Kept as text to avoid imposing a machine-integer limit.
    std::string degree;
    SourceSpan span{};
};

struct Parameter {
    std::string name;
    Type type;
    SourceSpan span{};
};

struct Expression;
struct Formula;
struct Statement;

using ExpressionPtr = std::shared_ptr<Expression>;
using FormulaPtr = std::shared_ptr<Formula>;
using StatementPtr = std::shared_ptr<Statement>;

struct IntegerLiteral {
    std::string value;
};

struct VariableReference {
    std::string name;
    SourceSpan span{};
    SymbolId symbol{0};
};

struct ResultReference {
    SymbolId symbol{0};
};

enum class UnaryOperator { Plus, Minus };

enum class BinaryOperator {
    Add,
    Subtract,
    Multiply,
    Divide,
    IntegerDivide,
    Modulo
};

struct UnaryExpression {
    UnaryOperator op{UnaryOperator::Plus};
    ExpressionPtr operand;
};

struct BinaryExpression {
    BinaryOperator op{BinaryOperator::Add};
    ExpressionPtr left;
    ExpressionPtr right;
};

enum class BuiltinFunction {
    Abs,
    Num,
    Den,
    ZeroPoly,
    Size,
    Coeff,
    SetCoeff
};

struct BuiltinCall {
    BuiltinFunction function{BuiltinFunction::Abs};
    std::vector<ExpressionPtr> arguments;
};

struct RatConstructor {
    ExpressionPtr numerator;
    ExpressionPtr denominator;
};

using ExpressionNode = std::variant<
    IntegerLiteral,
    VariableReference,
    ResultReference,
    UnaryExpression,
    BinaryExpression,
    BuiltinCall,
    RatConstructor
>;

struct Expression {
    ExpressionNode node;
    SourceSpan span{};
    std::optional<Type> type{};
};

enum class ComparisonOperator { Equal, NotEqual, Less, LessEqual, Greater, GreaterEqual };

struct BooleanLiteral {
    bool value{false};
};

struct Comparison {
    ExpressionPtr left;
    ComparisonOperator op{ComparisonOperator::Equal};
    ExpressionPtr right;
};

struct NotFormula {
    FormulaPtr operand;
};

struct AndFormula {
    FormulaPtr left;
    FormulaPtr right;
};

struct OrFormula {
    FormulaPtr left;
    FormulaPtr right;
};

struct ImpliesFormula {
    FormulaPtr left;
    FormulaPtr right;
};

struct ForAllFormula {
    std::string variable;
    FormulaPtr body;
    SymbolId symbol{0};
};

using FormulaNode = std::variant<
    BooleanLiteral,
    Comparison,
    NotFormula,
    AndFormula,
    OrFormula,
    ImpliesFormula,
    ForAllFormula
>;

struct Formula {
    FormulaNode node;
    SourceSpan span{};
};

struct VariableDeclaration {
    std::string name;
    Type type;
    ExpressionPtr initializer;
    SourceSpan span{};
};

struct Block {
    std::vector<StatementPtr> statements;
    SourceSpan span{};
};

struct Assignment {
    VariableReference target;
    ExpressionPtr value;
};

struct IfStatement {
    Formula condition;
    Block then_block;
    Block else_block;
};

struct WhileStatement {
    Formula condition;
    Formula invariant;
    Block body;
};

struct AssertStatement {
    Formula condition;
};

struct AssumeStatement {
    Formula condition;
};

using StatementNode = std::variant<
    Assignment,
    IfStatement,
    WhileStatement,
    AssertStatement,
    AssumeStatement
>;

struct Statement {
    StatementNode node;
    SourceSpan span{};
};

struct ReturnStatement {
    ExpressionPtr value;
    SourceSpan span{};
};

struct Program {
    std::string name;
    std::vector<Parameter> parameters;
    Type return_type;
    Formula requires_formula;
    Formula ensures;
    std::vector<VariableDeclaration> local_variables;
    std::vector<StatementPtr> statements;
    ReturnStatement return_statement;
    SourceSpan span{};
};

} // namespace vfy::ast
