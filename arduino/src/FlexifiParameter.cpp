#include "FlexifiParameter.h"
// Only include flexifi/ headers in .cpp files: a sketch may have a variable named "flexifi", which
// would clash with the namespace.
#include "flexifi/parameter.hpp"

namespace {

static_assert(static_cast<int>(ParameterType::HIDDEN) == static_cast<int>(flexifi::FieldType::Hidden),
              "ParameterType and FieldType must have the same order");

std::string toStd(const String& text) {
    return std::string(text.c_str(), text.length());
}

flexifi::Parameter toShared(const FlexifiParameter& parameter) {
    flexifi::Parameter shared;
    shared.id = toStd(parameter.getID());
    shared.label = toStd(parameter.getLabel());
    shared.type = static_cast<flexifi::FieldType>(parameter.getType());
    shared.max_length = parameter.getMaxLength() > 0 ? parameter.getMaxLength() : 0;
    shared.required = parameter.isRequired();
    shared.placeholder = toStd(parameter.getPlaceholder());
    for (int i = 0; parameter.getOptions() && i < parameter.getOptionCount(); i++) {
        shared.options.push_back(toStd(parameter.getOptions()[i]));
    }
    // Custom HTML may offer choices that are not in the options.
    if (shared.type == flexifi::FieldType::Select && !parameter.getCustomHTML().isEmpty()) {
        shared.type = flexifi::FieldType::Text;
    }
    return shared;
}

const char LABEL_END[] = "</label>";

}  // namespace

FlexifiParameter::FlexifiParameter(const String& id, const String& label, const String& defaultValue, 
                                  int maxLength, ParameterType type) :
    _id(id),
    _label(label),
    _value(defaultValue),
    _defaultValue(defaultValue),
    _placeholder(""),
    _customHTML(""),
    _options(nullptr),
    _maxLength(maxLength),
    _optionCount(0),
    _type(type),
    _required(false) {
}

FlexifiParameter::FlexifiParameter(const String& id, const String& label, const String& defaultValue, 
                                  int maxLength, const String& customHTML) :
    _id(id),
    _label(label),
    _value(defaultValue),
    _defaultValue(defaultValue),
    _placeholder(""),
    _customHTML(customHTML),
    _options(nullptr),
    _maxLength(maxLength),
    _optionCount(0),
    _type(ParameterType::TEXT),
    _required(false) {
}

FlexifiParameter::FlexifiParameter(const String& id, const String& label, const String& defaultValue,
                                  const String* options, int optionCount) :
    _id(id),
    _label(label),
    _value(defaultValue),
    _defaultValue(defaultValue),
    _placeholder(""),
    _customHTML(""),
    _options(nullptr),
    _maxLength(100),
    _optionCount(optionCount),
    _type(ParameterType::SELECT),
    _required(false) {
    
    if (options && optionCount > 0) {
        _copyOptions(options, optionCount);
    }
}

FlexifiParameter::FlexifiParameter(const FlexifiParameter& other) :
    _id(other._id),
    _label(other._label),
    _value(other._value),
    _defaultValue(other._defaultValue),
    _placeholder(other._placeholder),
    _customHTML(other._customHTML),
    _options(nullptr),
    _maxLength(other._maxLength),
    _optionCount(other._optionCount),
    _type(other._type),
    _required(other._required) {
    
    if (other._options && other._optionCount > 0) {
        _copyOptions(other._options, other._optionCount);
    }
}

FlexifiParameter& FlexifiParameter::operator=(const FlexifiParameter& other) {
    if (this != &other) {
        _clearOptions();
        
        _id = other._id;
        _label = other._label;
        _value = other._value;
        _defaultValue = other._defaultValue;
        _placeholder = other._placeholder;
        _customHTML = other._customHTML;
        _maxLength = other._maxLength;
        _optionCount = other._optionCount;
        _type = other._type;
        _required = other._required;
        
        if (other._options && other._optionCount > 0) {
            _copyOptions(other._options, other._optionCount);
        }
    }
    return *this;
}

FlexifiParameter::~FlexifiParameter() {
    _clearOptions();
}

String FlexifiParameter::getID() const {
    return _id;
}

String FlexifiParameter::getLabel() const {
    return _label;
}

String FlexifiParameter::getValue() const {
    return _value;
}

String FlexifiParameter::getDefaultValue() const {
    return _defaultValue;
}

int FlexifiParameter::getMaxLength() const {
    return _maxLength;
}

ParameterType FlexifiParameter::getType() const {
    return _type;
}

String FlexifiParameter::getCustomHTML() const {
    return _customHTML;
}

String* FlexifiParameter::getOptions() const {
    return _options;
}

int FlexifiParameter::getOptionCount() const {
    return _optionCount;
}

String FlexifiParameter::getPlaceholder() const {
    return _placeholder;
}

bool FlexifiParameter::isRequired() const {
    return _required;
}

void FlexifiParameter::setValue(const String& value) {
    _value = value;
}

void FlexifiParameter::setPlaceholder(const String& placeholder) {
    _placeholder = placeholder;
}

void FlexifiParameter::setRequired(bool required) {
    _required = required;
}

void FlexifiParameter::setCustomHTML(const String& html) {
    _customHTML = html;
}

String FlexifiParameter::generateHTML() const {
    if (!_customHTML.isEmpty()) {
        return _customHTML;
    }
    
    return String(flexifi::render_parameter(toShared(*this), toStd(_value)).c_str());
}

String FlexifiParameter::generateLabel() const {
    // The escaped label cannot contain a tag itself. A hidden field has none.
    const std::string html = flexifi::render_parameter(toShared(*this), toStd(_value));
    const size_t start = html.find("<label");
    if (start == std::string::npos) {
        return "";
    }
    const size_t end = html.find(LABEL_END) + strlen(LABEL_END);
    return String(html.substr(start, end - start).c_str());
}

String FlexifiParameter::generateInput() const {
    const std::string html = flexifi::render_parameter(toShared(*this), toStd(_value));
    const size_t label = html.find(LABEL_END);
    if (label == std::string::npos) {
        return String(html.c_str());
    }
    const size_t start = label + strlen(LABEL_END);
    return String(html.substr(start, html.rfind("</div>") - start).c_str());
}

bool FlexifiParameter::validate() const {
    return getValidationError().isEmpty();
}

String FlexifiParameter::getValidationError() const {
    return String(flexifi::parameter_error(toShared(*this), toStd(_value)).c_str());
}

// Private methods

void FlexifiParameter::_copyOptions(const String* options, int count) {
    _clearOptions();
    if (options && count > 0) {
        _options = new String[count];
        _optionCount = count;
        for (int i = 0; i < count; i++) {
            _options[i] = options[i];
        }
    }
}

void FlexifiParameter::_clearOptions() {
    if (_options) {
        delete[] _options;
        _options = nullptr;
        _optionCount = 0;
    }
}
