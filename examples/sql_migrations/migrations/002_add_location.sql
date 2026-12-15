ALTER TABLE devices ADD COLUMN location TEXT NOT NULL DEFAULT 'Hala A';
CREATE INDEX idx_devices_location ON devices(location);
