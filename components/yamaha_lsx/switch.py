import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch
from esphome.const import ENTITY_CATEGORY_CONFIG, ICON_POWER

from . import CONF_YAMAHA_LSX_ID, YamahaLSXHub, yamaha_lsx_ns

DEPENDENCIES = ["yamaha_lsx"]

CONF_AUDIO_POWER = "audio_power"
CONF_BLUETOOTH_CONNECTION = "bluetooth_connection"

YamahaLSXPowerSwitch = yamaha_lsx_ns.class_("YamahaLSXPowerSwitch", switch.Switch)
YamahaLSXConnectionSwitch = yamaha_lsx_ns.class_(
    "YamahaLSXConnectionSwitch", switch.Switch
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_YAMAHA_LSX_ID): cv.use_id(YamahaLSXHub),
        cv.Optional(CONF_AUDIO_POWER): switch.switch_schema(
            YamahaLSXPowerSwitch,
            icon=ICON_POWER,
        ),
        cv.Optional(CONF_BLUETOOTH_CONNECTION): switch.switch_schema(
            YamahaLSXConnectionSwitch,
            icon="mdi:bluetooth-connect",
            entity_category=ENTITY_CATEGORY_CONFIG,
            default_restore_mode="RESTORE_DEFAULT_ON",
        ),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_YAMAHA_LSX_ID])
    if CONF_AUDIO_POWER in config:
        sw = await switch.new_switch(config[CONF_AUDIO_POWER])
        cg.add(sw.set_parent(parent))
        cg.add(parent.set_power_switch(sw))
    if CONF_BLUETOOTH_CONNECTION in config:
        sw = await switch.new_switch(config[CONF_BLUETOOTH_CONNECTION])
        cg.add(sw.set_parent(parent))
        cg.add(parent.set_bt_connection_switch(sw))
